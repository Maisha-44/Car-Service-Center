// ipc.c
// Creates and removes the shared memory, the semaphores and the monitor.
// Also has small wrappers around sem_wait / sem_post.
// Owner: Member 1

#include "common.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

// Each process has its own copy of these counters after fork(),
// so no lock is needed.
op_count_t g_ops;

// make a semaphore that is shared between processes (pshared = 1)
static void make_sem(sem_t *sem, unsigned start_value)
{
    if (sem_init(sem, 1, start_value) != 0) {
        perror("sem_init");
        exit(1);
    }
}

// remove shared memory left over from a crashed earlier run
void ipc_remove_stale(void)
{
    shm_unlink(SHM_NAME);
}

shop_t *ipc_create(const config_t *cfg)
{
    ipc_remove_stale();

    // 1. create the shared memory object and give it the right size
    int fd = shm_open(SHM_NAME, O_CREAT | O_EXCL | O_RDWR, 0600);
    if (fd < 0) {
        perror("shm_open");
        exit(1);
    }
    if (ftruncate(fd, sizeof(shop_t)) != 0) {
        perror("ftruncate");
        exit(1);
    }

    // 2. map it into our memory (MAP_SHARED so children share it)
    shop_t *s = mmap(NULL, sizeof(shop_t), PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, 0);
    if (s == MAP_FAILED) {
        perror("mmap");
        exit(1);
    }
    close(fd);   // the mapping still works after closing the fd

    // 3. fill in the starting values
    memset(s, 0, sizeof(shop_t));
    s->cfg = *cfg;

    for (int i = 0; i < MAX_CHAIRS; i++) {
        s->slot_state[i] = SLOT_FREE;
        s->slot_ticket[i] = -1;
    }
    for (int t = 0; t < MAX_CUSTOMERS; t++) {
        s->tickets[t].slot = -1;
        s->tickets[t].mechanic = -1;
    }

    // 4. semaphores of the semaphore solution
    make_sem(&s->mutex, 1);
    make_sem(&s->customers, 0);
    make_sem(&s->terminal, 1);
    for (int i = 0; i < MAX_CHAIRS; i++)
        make_sem(&s->seat[i], 0);
    for (int i = 0; i < MAX_MECHANICS; i++) {
        make_sem(&s->done[i], 0);
        make_sem(&s->left[i], 0);
    }

    // 5. the monitor and its conditions
    mon_init(&s->mon);
    cond_init(&s->customer_waiting);
    cond_init(&s->terminal_free);
    for (int i = 0; i < MAX_CHAIRS; i++)
        cond_init(&s->my_turn[i]);
    for (int i = 0; i < MAX_MECHANICS; i++)
        cond_init(&s->job_done[i]);

    // 6. lock used only for measuring
    make_sem(&s->stat_lock, 1);

    return s;
}

void ipc_destroy(shop_t *s)
{
    sem_destroy(&s->mutex);
    sem_destroy(&s->customers);
    sem_destroy(&s->terminal);
    sem_destroy(&s->stat_lock);
    for (int i = 0; i < MAX_CHAIRS; i++) {
        sem_destroy(&s->seat[i]);
        cond_destroy(&s->my_turn[i]);
    }
    for (int i = 0; i < MAX_MECHANICS; i++) {
        sem_destroy(&s->done[i]);
        sem_destroy(&s->left[i]);
        cond_destroy(&s->job_done[i]);
    }
    cond_destroy(&s->customer_waiting);
    cond_destroy(&s->terminal_free);
    mon_destroy(&s->mon);

    munmap(s, sizeof(shop_t));
    shm_unlink(SHM_NAME);      // now /dev/shm is clean again
}

// wait (P). If a signal interrupts us (EINTR) we simply try again.
void P(sem_t *sem)
{
    while (sem_wait(sem) != 0) {
        if (errno != EINTR) {
            perror("sem_wait");
            exit(1);
        }
    }
    g_ops.sem_wait++;
}

// signal (V)
void V(sem_t *sem)
{
    if (sem_post(sem) != 0) {
        perror("sem_post");
        exit(1);
    }
    g_ops.sem_post++;
}

// wait, but give up after 'ms' milliseconds.
// Only used in buggy_wakeup so a lost wake-up can not hang the program.
int P_timed(sem_t *sem, double ms)
{
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);   // sem_timedwait needs REALTIME

    long add_ns = (long)(ms * 1000000.0);
    until.tv_sec += add_ns / 1000000000L;
    until.tv_nsec += add_ns % 1000000000L;
    if (until.tv_nsec >= 1000000000L) {
        until.tv_sec++;
        until.tv_nsec -= 1000000000L;
    }

    while (sem_timedwait(sem, &until) != 0) {
        if (errno == ETIMEDOUT)
            return -1;
        if (errno != EINTR) {
            perror("sem_timedwait");
            exit(1);
        }
    }
    g_ops.sem_wait++;
    return 0;
}

// take the semaphore only if it is free right now
int P_try(sem_t *sem)
{
    if (sem_trywait(sem) == 0) {
        g_ops.sem_wait++;
        return 0;
    }
    return -1;
}
