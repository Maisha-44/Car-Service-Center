// shop_monitor.c
// Mode "monitor": the correct solution with our monitor.
// Owner: Member 3
//
// Monitor "Shop"
//   shared data : seated, waiting, next_ticket, the chairs,
//                 terminal_busy, closing, tickets[].finished
//   conditions  : customer_waiting  - mechanics sleep here
//                 my_turn[i]        - the customer on chair i waits here
//                 job_done[m]       - the customer of mechanic m waits here
//                 terminal_free     - mechanics wait for the terminal
//   procedures  : get_service, next_customer, pay, finish, close
//
// Rules we follow:
//   - every procedure starts with mon_enter() and ends with mon_leave(),
//     and has only one way out, so the monitor is never left locked
//   - inside a procedure we only use cond_wait() and cond_signal()
//   - we use "if" around cond_wait(): with Hoare semantics the woken
//     process runs at once, so its condition is still true
//
// Why there is no lost wake-up here: the mechanic checks "waiting == 0"
// and calls cond_wait() while it is inside the monitor. A customer has
// to enter the monitor to change 'waiting', so it can not sneak in
// between the check and the sleep.

#include "common.h"
#include "shop.h"
#include "stats.h"

// ------------------------------------------------------------------
// customer: the whole visit is one monitor procedure
// ------------------------------------------------------------------
void monshop_get_service(shop_t *s, result_t *r)
{
    mon_enter(&s->mon);

    if (s->seated >= s->cfg.chairs) {
        r->balked = 1;
        vlog(s, "customer %3d: all %d chairs taken -> leaves", r->customer_id, s->cfg.chairs);
    } else {
        int ticket = s->next_ticket;
        s->next_ticket++;
        int slot = find_free_slot(s);

        s->slot_state[slot] = SLOT_WAITING;
        s->slot_ticket[slot] = ticket;
        s->tickets[ticket].slot = slot;
        s->seated++;
        s->waiting++;
        r->ticket = ticket;
        track_seated(s, ticket);
        vlog(s, "customer %3d: takes ticket %d, sits on chair %d (%d/%d seated)",
             r->customer_id, ticket, slot, s->seated, s->cfg.chairs);

        // wake one sleeping mechanic (does nothing if none is asleep)
        cond_signal(&s->mon, &s->customer_waiting);

        // wait until a mechanic calls me
        if (s->slot_state[slot] != SLOT_CALLED)
            cond_wait(&s->mon, &s->my_turn[slot]);

        // I was called: get up from the chair
        s->slot_state[slot] = SLOT_FREE;
        s->slot_ticket[slot] = -1;
        s->seated--;

        // wait until my car is serviced and paid
        int mech = s->tickets[ticket].mechanic;
        if (!s->tickets[ticket].finished)
            cond_wait(&s->mon, &s->job_done[mech]);

        r->mechanic = mech;
        r->start_ms = s->tickets[ticket].start_ms;
        r->end_ms = s->tickets[ticket].end_ms;
    }

    mon_leave(&s->mon);
}

// ------------------------------------------------------------------
// mechanic
// ------------------------------------------------------------------
int monshop_next_customer(shop_t *s, int mech, unsigned *rng)
{
    int ticket = -1;

    mon_enter(&s->mon);

    // check and sleep in one step (we are inside the monitor)
    if (s->waiting == 0 && !s->closing) {
        track_mechanic_sleeps(s);
        cond_wait(&s->mon, &s->customer_waiting);
    }

    if (s->waiting > 0) {          // if not, the shop is closing
        int slot = pick_waiting_slot(s, s->cfg.fifo, rng);
        ticket = s->slot_ticket[slot];
        s->slot_state[slot] = SLOT_CALLED;
        s->waiting--;
        s->tickets[ticket].mechanic = mech;
        s->tickets[ticket].start_ms = shop_time(s);
        track_claim(s, ticket);
        vlog(s, "mechanic %d: calls ticket %d (chair %d)", mech, ticket, slot);
        cond_signal(&s->mon, &s->my_turn[slot]);
    }

    mon_leave(&s->mon);
    return ticket;
}

// pay() is made of two short procedures. The 1 ms payment itself happens
// outside the monitor, otherwise everybody else would be blocked for 1 ms.
static void terminal_acquire(shop_t *s)
{
    mon_enter(&s->mon);
    if (s->terminal_busy)
        cond_wait(&s->mon, &s->terminal_free);
    s->terminal_busy = 1;
    track_terminal(s, +1);
    mon_leave(&s->mon);
}

static void terminal_release(shop_t *s)
{
    mon_enter(&s->mon);
    s->terminal_busy = 0;
    track_terminal(s, -1);
    cond_signal(&s->mon, &s->terminal_free);
    mon_leave(&s->mon);
}

double monshop_pay(shop_t *s, int mech)
{
    double asked = shop_time(s);
    terminal_acquire(s);
    double waited = shop_time(s) - asked;

    vlog(s, "mechanic %d: at the payment terminal (waited %.3f ms)", mech, waited);
    sleep_ms(PAYMENT_MS);

    terminal_release(s);
    return waited;
}

void monshop_finish(shop_t *s, int mech, int ticket)
{
    mon_enter(&s->mon);
    s->tickets[ticket].end_ms = shop_time(s);
    s->tickets[ticket].finished = 1;
    cond_signal(&s->mon, &s->job_done[mech]);   // the customer can go
    mon_leave(&s->mon);
}

// Called by the coordinator after the last customer: wake every mechanic.
void monshop_close(shop_t *s)
{
    mon_enter(&s->mon);
    s->closing = 1;
    track_close(s);
    for (int i = 0; i < s->cfg.mechanics; i++)
        cond_signal(&s->mon, &s->customer_waiting);
    mon_leave(&s->mon);
}
