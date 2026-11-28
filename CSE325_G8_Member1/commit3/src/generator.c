// generator.c
// The customer generator process.
// Owner: Member 1
//
// For every arrival it forks one customer process, then waits a random
// time (between 0 and 2 * gap_ms, so gap_ms on average).
// It also collects finished customers so no zombies are left behind.

#include "common.h"
#include "stats.h"

#include <errno.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

void generator_main(shop_t *s, int write_fd)
{
    unsigned rng = s->cfg.seed;
    int created = 0;

    for (int i = 0; i < s->cfg.customers; i++) {
        // --seconds: stop making new customers after T seconds
        if (s->cfg.seconds > 0 && shop_time(s) > s->cfg.seconds * 1000.0)
            break;

        pid_t pid = fork();
        if (pid < 0) {
            perror("generator: fork");
            break;
        }
        if (pid == 0) {                 // child = the new customer
            customer_main(s, i, write_fd);
            _exit(0);
        }
        created++;

        // collect customers that already finished (does not block)
        while (waitpid(-1, NULL, WNOHANG) > 0) {
        }

        sleep_ms(random_between(&rng, 0.0, 2.0 * s->cfg.gap_ms));
    }

    s->generated = created;

    // wait for all customers that are still inside
    while (1) {
        pid_t p = wait(NULL);
        if (p > 0 || errno == EINTR)
            continue;
        break;                          // ECHILD: no children left
    }
}
