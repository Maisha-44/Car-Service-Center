// shop_sem.c
// Mode "sem": the correct solution with semaphores.
// Mode "buggy_wakeup": the same code with one bug (lost wake-up).
// Owner: Member 2
//
// This is the "sleeping barber" problem with M barbers (mechanics),
// numbered tickets (FIFO) and one payment terminal.
//
// Semaphores (all live in shared memory):
//   mutex     = 1   protects seated, waiting, next_ticket and the chairs
//   customers = 0   number of waiting customers, mechanics sleep on it
//   seat[i]   = 0   the customer on chair i sleeps here until called
//   done[m]   = 0   mechanic m tells its customer "car is ready"
//   left[m]   = 0   the customer tells mechanic m "I have left"
//   terminal  = 1   the single payment terminal
//
// Customer                               Mechanic m
//   P(mutex)                               P(customers)          sleep
//   if all chairs full: V(mutex), leave    P(mutex)
//   take ticket, sit on a free chair i     pick chair with smallest ticket
//   V(mutex)                               mark it CALLED
//   V(customers)          wake a mechanic  V(mutex)
//   P(seat[i])            wait my turn     V(seat[i])            call it
//   P(mutex), free chair, V(mutex)         service 3..6 ms
//   P(done[m])            wait for car     P(terminal), pay, V(terminal)
//   V(left[m])                             V(done[m]), P(left[m])

// Why there is no deadlock: a process never waits on another semaphore
// while it holds 'mutex'. Every P(mutex) is followed by V(mutex) after a
// few lines of simple code. The other waits (seat, done, left) are
// one-to-one handshakes, and the matching V always comes.

#include "common.h"
#include "shop.h"
#include "stats.h"

static int is_buggy(const shop_t *s)
{
    return s->cfg.mode == MODE_BUGGY;
}

// ------------------------------------------------------------------
// customer side
// ------------------------------------------------------------------
void semshop_get_service(shop_t *s, result_t *r)
{
    // Checking the chairs and taking a ticket happen in ONE critical
    // section, so two customers can never take the last chair together.
    P(&s->mutex);

    if (s->seated >= s->cfg.chairs) {
        V(&s->mutex);
        r->balked = 1;
        vlog(s, "customer %3d: all %d chairs taken -> leaves", r->customer_id, s->cfg.chairs);
        return;
    }

    int ticket = s->next_ticket;
    s->next_ticket++;
    int slot = find_free_slot(s);      // there is one, because seated < W

    s->slot_state[slot] = SLOT_WAITING;
    s->slot_ticket[slot] = ticket;
    s->tickets[ticket].slot = slot;
    s->seated++;
    s->waiting++;
    r->ticket = ticket;
    track_seated(s, ticket);

    // buggy_wakeup: only wake a mechanic that SAYS it is asleep.
    // A mechanic that is just about to sleep is missed (see buggy_sleep).
    if (is_buggy(s) && s->sleeping > 0) {
        s->sleeping--;
        V(&s->customers);
    }

    vlog(s, "customer %3d: takes ticket %d, sits on chair %d (%d/%d seated)",
         r->customer_id, ticket, slot, s->seated, s->cfg.chairs);
    V(&s->mutex);

    // Correct version: always post. A semaphore remembers the post, so if
    // no mechanic is asleep right now, the next one will not go to sleep.
    if (!is_buggy(s))
        V(&s->customers);

    // wait until a mechanic calls exactly my chair
    P(&s->seat[slot]);

    // I was called, so I get up from my chair. I do it myself (not the
    // mechanic) so nobody else can sit here and steal my seat[] post.
    P(&s->mutex);
    s->slot_state[slot] = SLOT_FREE;
    s->slot_ticket[slot] = -1;
    s->seated--;
    int mech = s->tickets[ticket].mechanic;
    V(&s->mutex);

    // wait until my car is serviced AND paid, then say goodbye
    P(&s->done[mech]);
    V(&s->left[mech]);

    r->mechanic = mech;
    r->start_ms = s->tickets[ticket].start_ms;
    r->end_ms = s->tickets[ticket].end_ms;
}

// ------------------------------------------------------------------
// mechanic side
// ------------------------------------------------------------------

// THE BUG (buggy_wakeup only): the mechanic looks at 'waiting' without
// holding the mutex. This can happen:
//   1. mechanic reads waiting == 0       -> decides to sleep
//   2. a customer sits, sees sleeping == 0, so it does not wake anyone
//   3. mechanic writes sleeping++ and sleeps
// Now a customer waits while a mechanic sleeps = lost wake-up.
static void buggy_sleep(shop_t *s, int mech)
{
    if (s->waiting > 0)            // BUG: read without the mutex
        return;                    // looks like there is work

    sleep_ms(RACE_WINDOW_MS);      // makes the bad timing more likely

    P(&s->mutex);
    s->sleeping++;
    track_mechanic_sleeps(s);
    if (s->waiting > 0)
        vlog(s, "mechanic %d: saw 0 waiting, but %d customer(s) arrived meanwhile "
                "and nobody woke me -> LOST WAKE-UP, I sleep anyway", mech, s->waiting);
    else
        vlog(s, "mechanic %d: sleeps", mech);
    V(&s->mutex);

    if (P_timed(&s->customers, WATCHDOG_MS) == 0)
        return;                    // a customer woke me up

    // Nobody woke me within WATCHDOG_MS. Maybe a post came in just now;
    // if so take it, otherwise I am not sleeping any more.
    P(&s->mutex);
    if (P_try(&s->customers) != 0) {
        s->sleeping--;
        track_mechanic_wakes_itself(s);
        if (s->waiting > 0)
            vlog(s, "mechanic %d: watchdog woke me, %d customer(s) were waiting "
                    "-> LOST WAKE-UP", mech, s->waiting);
    }
    V(&s->mutex);
}

int semshop_next_customer(shop_t *s, int mech, unsigned *rng)
{
    (void)rng;     // sem mode always serves in ticket order

    while (1) {
        if (is_buggy(s)) {
            buggy_sleep(s, mech);
        } else {
            track_mechanic_sleeps(s);
            P(&s->customers);      // sleep until a customer is waiting
        }

        P(&s->mutex);
        int slot = pick_waiting_slot(s, 1, NULL);   // smallest ticket

        if (slot < 0) {            // nobody is waiting
            int closing = s->closing;
            V(&s->mutex);
            if (closing)
                return -1;         // the shop is closed, go home
            continue;              // (only happens in buggy_wakeup)
        }

        // Mark the chair CALLED while holding the mutex, so no other
        // mechanic can call the same customer.
        int ticket = s->slot_ticket[slot];
        s->slot_state[slot] = SLOT_CALLED;
        s->waiting--;
        s->tickets[ticket].mechanic = mech;
        s->tickets[ticket].start_ms = shop_time(s);
        track_claim(s, ticket);
        vlog(s, "mechanic %d: calls ticket %d (chair %d)", mech, ticket, slot);
        V(&s->mutex);

        V(&s->seat[slot]);         // wake exactly that customer
        return ticket;
    }
}

// Only one mechanic at the terminal. Returns how long we waited for it.
// The terminal semaphore starts at 1, so it works like a lock:
// the first mechanic gets in, the others block in P(terminal) until
// the one inside calls V(terminal).
double semshop_pay(shop_t *s, int mech)
{
    double asked = shop_time(s);
    P(&s->terminal);
    double waited = shop_time(s) - asked;

    track_terminal(s, +1);
    vlog(s, "mechanic %d: at the payment terminal (waited %.3f ms)", mech, waited);
    sleep_ms(PAYMENT_MS);
    track_terminal(s, -1);

    V(&s->terminal);
    return waited;
}

void semshop_finish(shop_t *s, int mech, int ticket)
{
    // Only this mechanic writes this ticket now. The customer reads it
    // after P(done), so the semaphore makes sure it sees the new values.
    s->tickets[ticket].end_ms = shop_time(s);
    s->tickets[ticket].finished = 1;

    V(&s->done[mech]);     // "your car is ready"
    P(&s->left[mech]);     // wait until the customer has really left
}

// Called by the coordinator after the last customer: wake the mechanics.
void semshop_close(shop_t *s)
{
    P(&s->mutex);
    s->closing = 1;
    int to_wake = s->cfg.mechanics;     // sem: every mechanic is in P(customers)
    if (is_buggy(s)) {
        to_wake = s->sleeping;          // buggy: only the ones that sleep
        s->sleeping = 0;
    }
    track_close(s);
    V(&s->mutex);

    for (int i = 0; i < to_wake; i++)
        V(&s->customers);
}
