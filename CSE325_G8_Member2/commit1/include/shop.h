// shop.h
// The jobs of the service center. Every mode has its own version.
// Owner: Member 2
//
//   customer:    get_service()   - balk, or sit, wait for my turn,
//                                  wait until my car is done and paid
//   mechanic:    next_customer() - sleep until someone waits, then call
//                                  the next ticket (-1 means closing time)
//                pay()           - use the payment terminal
//                finish()        - tell the customer the car is ready
//   coordinator: close()         - wake all mechanics at the end

#ifndef SHOP_H
#define SHOP_H

#include <stdlib.h>
#include "common.h"

// mode nosync (shop_nosync.c, Member 2)
void   nosync_get_service(shop_t *s, result_t *r);
int    nosync_next_customer(shop_t *s, int mech, unsigned *rng);
double nosync_pay(shop_t *s, int mech);
void   nosync_finish(shop_t *s, int mech, int ticket);
void   nosync_close(shop_t *s);

// modes sem and buggy_wakeup (shop_sem.c, Member 2)
void   semshop_get_service(shop_t *s, result_t *r);
int    semshop_next_customer(shop_t *s, int mech, unsigned *rng);
double semshop_pay(shop_t *s, int mech);
void   semshop_finish(shop_t *s, int mech, int ticket);
void   semshop_close(shop_t *s);

// mode monitor (shop_monitor.c, Member 3)
void   monshop_get_service(shop_t *s, result_t *r);
int    monshop_next_customer(shop_t *s, int mech, unsigned *rng);
double monshop_pay(shop_t *s, int mech);
void   monshop_finish(shop_t *s, int mech, int ticket);
void   monshop_close(shop_t *s);

// Two small helpers used by all modes.
// Call them while holding the mutex or while inside the monitor.

// returns the first free chair, or -1 if all chairs are taken
static inline int find_free_slot(const shop_t *s)
{
    for (int i = 0; i < s->cfg.chairs; i++) {
        if (s->slot_state[i] == SLOT_FREE)
            return i;
    }
    return -1;
}

// returns the chair of the customer to call next, or -1 if nobody waits
// fifo = 1: the smallest ticket number
// fifo = 0: any waiting customer (picked at random)
static inline int pick_waiting_slot(const shop_t *s, int fifo, unsigned *rng)
{
    int list[MAX_CHAIRS];
    int count = 0;
    int best = -1;

    for (int i = 0; i < s->cfg.chairs; i++) {
        if (s->slot_state[i] != SLOT_WAITING)
            continue;
        list[count] = i;
        count++;
        if (best == -1 || s->slot_ticket[i] < s->slot_ticket[best])
            best = i;
    }

    if (count == 0)
        return -1;
    if (fifo)
        return best;
    return list[rand_r(rng) % count];
}

#endif
