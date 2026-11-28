// shop_nosync.c
// Mode "nosync": the same work as the other modes but WITHOUT any lock.
// Owner: Member 2
//
// Nobody blocks here. Mechanics and customers keep looking at the shared
// data and take a short nap (POLL_MS) between two looks. Because there is
// no mutex, these things can go wrong (the CHECK lines show them):
//   - two customers get the same ticket number
//   - more than W customers sit down
//   - two mechanics call the same customer (one car served twice)
//   - two mechanics use the terminal at the same time
//   - the 'waiting' counter becomes wrong, so a customer is never called
//   - a mechanic naps while a customer is already waiting
// No extra delay is added: these races happen on their own.

#include "common.h"
#include "shop.h"
#include "stats.h"

// The customer gives up and goes home.
static void give_up(shop_t *s, result_t *r, int slot, int ticket)
{
    // free the chair only if nobody else has taken it over
    if (s->slot_ticket[slot] == ticket) {
        s->slot_state[slot] = SLOT_FREE;
        s->slot_ticket[slot] = -1;
    }
    s->seated = s->seated - 1;
    track_gave_up(s, ticket);
    r->lost = 1;
    vlog(s, "customer %3d: ticket %d was never called -> lost", r->customer_id, ticket);
}

void nosync_get_service(shop_t *s, result_t *r)
{
    int W = s->cfg.chairs;

    if (s->seated >= W) {
        r->balked = 1;
        vlog(s, "customer %3d: all chairs taken -> leaves", r->customer_id);
        return;
    }

    // read, then write back later: two customers can read the same value
    int ticket = s->next_ticket;
    s->next_ticket = ticket + 1;
    s->seated++;

    int slot = find_free_slot(s);
    if (slot < 0)
        slot = ticket % W;           // no free chair: sits on someone's chair

    s->slot_ticket[slot] = ticket;
    s->slot_state[slot] = SLOT_WAITING;
    s->waiting = s->waiting + 1;
    s->tickets[ticket].slot = slot;
    r->ticket = ticket;
    track_seated(s, ticket);
    vlog(s, "customer %3d: takes ticket %d, chair %d", r->customer_id, ticket, slot);

    // keep looking until a mechanic calls our ticket
    double since = shop_time(s);
    while (!(s->slot_state[slot] == SLOT_CALLED && s->slot_ticket[slot] == ticket)) {
        if (shop_time(s) - since > LOST_AFTER_MS) {
            give_up(s, r, slot, ticket);
            return;
        }
        sleep_ms(POLL_MS);
    }

    // called: get up from the chair
    s->slot_state[slot] = SLOT_FREE;
    s->slot_ticket[slot] = -1;
    s->seated = s->seated - 1;

    // keep looking until the car is done
    since = shop_time(s);
    while (!s->tickets[ticket].finished) {
        if (shop_time(s) - since > LOST_AFTER_MS) {
            r->lost = 1;
            return;
        }
        sleep_ms(POLL_MS);
    }

    r->mechanic = s->tickets[ticket].mechanic;
    r->start_ms = s->tickets[ticket].start_ms;
    r->end_ms = s->tickets[ticket].end_ms;
}

// The mechanic polls: look at 'waiting', and if it is 0 take a short nap.
// While it naps, a customer may already be sitting there; the
// idle_while_waiting check counts this lost time.
int nosync_next_customer(shop_t *s, int mech, unsigned *rng)
{
    (void)rng;

    while (1) {
        if (s->waiting > 0) {
            int slot = pick_waiting_slot(s, 1, NULL);
            if (slot >= 0) {
                // another mechanic may pick the same chair at the same time
                int ticket = s->slot_ticket[slot];
                s->slot_state[slot] = SLOT_CALLED;
                s->waiting = s->waiting - 1;
                s->tickets[ticket].mechanic = mech;
                s->tickets[ticket].start_ms = shop_time(s);
                track_claim(s, ticket);
                vlog(s, "mechanic %d: calls ticket %d (chair %d)", mech, ticket, slot);
                return ticket;
            }
        }

        if (s->closing)
            return -1;

        // nobody waiting (as far as we can see): nap and look again
        track_mechanic_sleeps(s);
        sleep_ms(POLL_MS);
        track_mechanic_wakes_itself(s);
    }
}

double nosync_pay(shop_t *s, int mech)
{
    double asked = shop_time(s);

    while (s->terminal_busy)       // two mechanics may both see "free"
        sleep_ms(POLL_MS);
    s->terminal_busy = 1;
    double waited = shop_time(s) - asked;

    track_terminal(s, +1);
    vlog(s, "mechanic %d: at the payment terminal", mech);
    sleep_ms(PAYMENT_MS);
    track_terminal(s, -1);

    s->terminal_busy = 0;
    return waited;
}

void nosync_finish(shop_t *s, int mech, int ticket)
{
    (void)mech;
    s->tickets[ticket].end_ms = shop_time(s);
    s->tickets[ticket].finished = 1;
}

void nosync_close(shop_t *s)
{
    s->closing = 1;
}
