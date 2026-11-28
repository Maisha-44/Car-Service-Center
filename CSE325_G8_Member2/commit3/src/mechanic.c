// mechanic.c
// One mechanic process (there are M of them).
// Owner: Member 2
//
// Repeats: wait for the next customer -> service 3..6 ms
//          -> pay at the terminal (1 ms) -> tell the customer "done"
// until there are no more customers.

#include "common.h"
#include "shop.h"
#include "stats.h"

#include <string.h>

void mechanic_main(shop_t *s, int id)
{
    memset(&g_ops, 0, sizeof(g_ops));
    unsigned rng = s->cfg.seed * 31u + (unsigned)id * 7919u + 1u;   // own random numbers

    double busy = 0;
    double term_wait = 0;
    int jobs = 0;
    run_mode_t mode = s->cfg.mode;

    // the same loop for every mode; only the called functions change
    while (1) {
        // 1. get the next customer (-1 = the shop is closing)
        int ticket;
        if (mode == MODE_NOSYNC)
            ticket = nosync_next_customer(s, id, &rng);
        else if (mode == MODE_MONITOR)
            ticket = monshop_next_customer(s, id, &rng);
        else
            ticket = semshop_next_customer(s, id, &rng);

        if (ticket < 0)
            break;

        // 2. service the car
        double started = shop_time(s);
        double work = random_between(&rng, SERVICE_MIN_MS, SERVICE_MAX_MS);
        vlog(s, "mechanic %d: services ticket %d for %.2f ms", id, ticket, work);
        sleep_ms(work);

        // 3. take the payment, 4. give the car back
        if (mode == MODE_NOSYNC) {
            term_wait += nosync_pay(s, id);
            nosync_finish(s, id, ticket);
        } else if (mode == MODE_MONITOR) {
            term_wait += monshop_pay(s, id);
            monshop_finish(s, id, ticket);
        } else {
            term_wait += semshop_pay(s, id);
            semshop_finish(s, id, ticket);
        }

        // busy time = service + waiting for the terminal + payment
        busy += shop_time(s) - started;
        jobs++;
    }

    // Save my numbers for the final report. The coordinator reads them
    // after waitpid(), so they are complete by then.
    // Every mechanic writes only its own entry, so no lock is needed.
    s->busy_ms[id] = busy;
    s->term_wait_ms[id] = term_wait;
    s->jobs[id] = jobs;
    s->mech_ops[id] = g_ops;
    vlog(s, "mechanic %d: goes home after %d cars", id, jobs);
}
