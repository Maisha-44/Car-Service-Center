// customer.c
// One customer process. It lives only for one visit.
// Owner: Member 2
//
//   1. arrive and remember the time
//   2. get service (or leave if all chairs are full)
//   3. send one result record to the coordinator through the pipe
//   4. exit (the generator collects the dead child)

#include "common.h"
#include "shop.h"
#include "stats.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

void customer_main(shop_t *s, int id, int write_fd)
{
    memset(&g_ops, 0, sizeof(g_ops));    // count only my own operations

    result_t r;
    memset(&r, 0, sizeof(r));
    r.customer_id = id;
    r.ticket = -1;
    r.mechanic = -1;
    r.arrival_ms = shop_time(s);

    // Call the get_service() of the selected mode. Each version does the
    // same steps; only the way it synchronises is different.
    if (s->cfg.mode == MODE_NOSYNC)
        nosync_get_service(s, &r);
    else if (s->cfg.mode == MODE_MONITOR)
        monshop_get_service(s, &r);
    else
        semshop_get_service(s, &r);      // sem and buggy_wakeup

    if (!r.balked && !r.lost)
        vlog(s, "customer %3d: ticket %d done by mechanic %d, waited %.3f ms, leaves",
             id, r.ticket, r.mechanic, r.start_ms - r.arrival_ms);

    r.ops = g_ops;

    // The record is smaller than PIPE_BUF, so this write is atomic:
    // records of different customers never get mixed in the pipe.
    if (write(write_fd, &r, sizeof(r)) != (ssize_t)sizeof(r))
        perror("customer: write to pipe");
}
