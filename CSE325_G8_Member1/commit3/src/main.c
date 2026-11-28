// main.c
// The coordinator process (the "boss" of the program).
// Owner: Member 1
//
// What it does, in order:
//   1. read the command line options (args.c)
//   2. create shared memory, semaphores, monitor (ipc.c) and the pipe
//   3. fork M mechanics and 1 customer generator
//   4. read one result record per customer from the pipe
//   5. wait for the generator, close the shop, wait for the mechanics
//   6. print the statistics and CHECK lines (stats.c)
//   7. remove all IPC objects (also when the user presses Ctrl+C)

#include "common.h"
#include "shop.h"
#include "stats.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

// set to 1 by the Ctrl+C handler
static volatile sig_atomic_t g_interrupted = 0;

// remembered so that Ctrl+C can clean up
static shop_t *g_shop = NULL;
static pid_t g_mech_pid[MAX_MECHANICS];
static int g_mech_count = 0;
static pid_t g_gen_pid = -1;

// ------------------------------------------------------------------
// Ctrl+C
// ------------------------------------------------------------------

// A signal handler should do almost nothing, so we only set a flag.
static void on_sigint(int sig)
{
    (void)sig;
    g_interrupted = 1;
}

// Stop every child, collect them, remove the IPC objects and quit.
static void emergency_exit(void)
{
    fprintf(stderr, "\ninterrupted: stopping all processes and removing IPC objects\n");

    if (g_gen_pid > 0)
        kill(-g_gen_pid, SIGKILL);       // the generator and all its customers
    for (int i = 0; i < g_mech_count; i++)
        kill(g_mech_pid[i], SIGKILL);

    while (wait(NULL) > 0 || errno == EINTR) {
    }

    if (g_shop != NULL)
        ipc_destroy(g_shop);
    exit(130);
}

// waitpid that also notices Ctrl+C
static void wait_for(pid_t pid)
{
    while (waitpid(pid, NULL, 0) < 0) {
        if (errno != EINTR)
            return;
        if (g_interrupted)
            emergency_exit();
    }
}

// Read one whole result_t from the pipe.
// Returns 1 if we got a record, 0 when the pipe is closed (EOF).
static int read_record(int fd, result_t *r)
{
    char *p = (char *)r;
    size_t left = sizeof(*r);

    while (left > 0) {
        ssize_t got = read(fd, p, left);
        if (got == 0)
            return 0;                      // every writer has closed the pipe
        if (got < 0) {
            if (g_interrupted)
                emergency_exit();
            if (errno == EINTR)
                continue;
            perror("read pipe");
            return 0;
        }
        p += got;
        left -= (size_t)got;
    }
    return 1;
}

// ------------------------------------------------------------------
// main
// ------------------------------------------------------------------

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);      // no buffering: output in the right order

    config_t cfg;
    parse_args(argc, argv, &cfg);

    // Ctrl+C handler. No SA_RESTART, so a blocked read() or waitpid()
    // returns with EINTR and we can react.
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_sigint;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    // Create the IPC objects BEFORE fork(), so the children share them.
    g_shop = ipc_create(&cfg);
    shop_t *s = g_shop;

    int fd[2];
    if (pipe(fd) != 0) {
        perror("pipe");
        ipc_destroy(s);
        return 1;
    }

    printf("Car Service Center: mode=%s M=%d W=%d N=%d gap=%.2f ms seed=%u\n",
           mode_name(cfg.mode), cfg.mechanics, cfg.chairs, cfg.customers,
           cfg.gap_ms, cfg.seed);

    s->t0_ms = now_ms();

    // ---- start the mechanics ----
    // fork() returns 0 in the child (it becomes a mechanic) and the
    // child's pid in the parent (we keep it for waitpid()).
    for (int i = 0; i < cfg.mechanics; i++) {
        pid_t pid = fork();
        if (pid < 0) {
            perror("fork mechanic");
            emergency_exit();
        }
        if (pid == 0) {
            signal(SIGINT, SIG_DFL);
            signal(SIGTERM, SIG_DFL);
            close(fd[0]);                  // mechanics do not use the pipe
            close(fd[1]);
            mechanic_main(s, i);
            _exit(0);
        }
        g_mech_pid[g_mech_count] = pid;
        g_mech_count++;
    }

    // ---- start the customer generator ----
    pid_t gen = fork();
    if (gen < 0) {
        perror("fork generator");
        emergency_exit();
    }
    if (gen == 0) {
        setpgid(0, 0);                     // own process group: easy to kill all customers
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        close(fd[0]);
        generator_main(s, fd[1]);
        _exit(0);
    }
    setpgid(gen, gen);                     // also done here, so there is no race
    g_gen_pid = gen;

    // ---- read one record per customer ----
    // read() blocks while the pipe is empty (no busy waiting) and returns
    // 0 (EOF) only when the generator and every customer have finished.
    close(fd[1]);                          // otherwise read() would never see EOF

    result_t *res = malloc(sizeof(result_t) * cfg.customers);
    if (res == NULL) {
        perror("malloc");
        emergency_exit();
    }
    int n = 0;
    result_t r;
    while (read_record(fd[0], &r)) {
        if (n < cfg.customers) {
            res[n] = r;
            n++;
        }
    }
    close(fd[0]);
    if (g_interrupted)
        emergency_exit();

    wait_for(gen);                         // all customers are finished now
    g_gen_pid = -1;
    double elapsed = shop_time(s);

    // ---- closing time: wake the mechanics and wait for them ----
    // Sleeping mechanics must be woken, otherwise waitpid() waits forever.
    memset(&g_ops, 0, sizeof(g_ops));
    if (cfg.mode == MODE_NOSYNC)
        nosync_close(s);
    else if (cfg.mode == MODE_MONITOR)
        monshop_close(s);
    else
        semshop_close(s);
    s->coord_ops = g_ops;

    for (int i = 0; i < g_mech_count; i++)
        wait_for(g_mech_pid[i]);
    g_mech_count = 0;

    // ---- report and clean up ----
    // exit status 1 if any CHECK failed (make test uses this)
    int failed = stats_report(s, res, n, elapsed);
    free(res);
    ipc_destroy(s);
    g_shop = NULL;

    if (failed > 0)
        return 1;      // at least one CHECK failed
    return 0;          // everything passed
}
