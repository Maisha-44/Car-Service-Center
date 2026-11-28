// stats.c
// Time, verbose printing and the bookkeeping for the CHECK lines.
// (The final report itself is in report.c.)
// Owner: Member 3

#include "common.h"
#include "stats.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

// ==================================================================
// time
// ==================================================================

double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1000000.0;
}

double shop_time(const shop_t *s)
{
    return now_ms() - s->t0_ms;
}

void sleep_ms(double ms)
{
    struct timespec ts;
    ts.tv_sec = (time_t)(ms / 1000.0);
    ts.tv_nsec = (long)((ms - ts.tv_sec * 1000.0) * 1000000.0);
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
    }   // a signal woke us early: sleep the rest
}

// random number between lo and hi; the same seed gives the same numbers
double random_between(unsigned *seed, double lo, double hi)
{
    return lo + (hi - lo) * (rand_r(seed) / (double)RAND_MAX);
}

// ==================================================================
// --verbose printing
// ==================================================================

// One write() per line, so lines from different processes never mix.
void vlog(const shop_t *s, const char *fmt, ...)
{
    if (!s->cfg.verbose)
        return;

    char line[256];
    int n = snprintf(line, sizeof(line), "[%9.3f ms] ", shop_time(s));

    va_list args;
    va_start(args, fmt);
    n += vsnprintf(line + n, sizeof(line) - n - 1, fmt, args);
    va_end(args);

    if (n > (int)sizeof(line) - 2)
        n = sizeof(line) - 2;
    line[n++] = '\n';
    if (write(STDOUT_FILENO, line, n) < 0)
        perror("write");
}

// ==================================================================
// Bookkeeping for the CHECK lines. We keep a small "shadow" picture:
//   idle_mechs     - mechanics that sleep and that nobody woke up
//   unsignalled    - waiting customers for whom no wake-up was sent
//   stored_wakeups - V(customers) done when no mechanic was asleep
// While idle_mechs > 0 AND unsignalled > 0, a mechanic sleeps although a
// customer waits; that time is added to idle_total_ms.
// It has its own lock (stat_lock), so it also works in nosync. In monitor
// mode we are already inside the monitor, so we skip the lock there.
// ==================================================================

static void lock_stats(shop_t *s)
{
    if (s->cfg.mode == MODE_MONITOR)
        return;
    while (sem_wait(&s->stat_lock) != 0 && errno == EINTR) {
    }   // retry if a signal interrupted us
}

static void unlock_stats(shop_t *s)
{
    if (s->cfg.mode == MODE_MONITOR)
        return;
    sem_post(&s->stat_lock);
}

// add the time since the last change, if a mechanic slept while a
// customer was waiting
static void add_idle_time(shop_t *s)
{
    double t = shop_time(s);
    if (s->idle_mechs > 0 && s->unsignalled > 0)
        s->idle_total_ms += t - s->idle_last_ms;
    s->idle_last_ms = t;
}

// a customer just sat down
void track_seated(shop_t *s, int ticket)
{
    run_mode_t mode = s->cfg.mode;
    int sends_wakeup = (mode != MODE_NOSYNC);   // nosync never wakes anyone
    int remembered = (mode == MODE_SEM);        // only a semaphore remembers

    lock_stats(s);
    add_idle_time(s);

    if (sends_wakeup && s->idle_mechs > 0) {
        s->idle_mechs--;                         // one sleeper is woken up
        s->tickets[ticket].unsignalled = 0;
    } else if (remembered) {
        s->stored_wakeups++;                     // kept in the semaphore
        s->tickets[ticket].unsignalled = 0;
    } else {
        s->unsignalled++;                        // nobody was told
        s->tickets[ticket].unsignalled = 1;
    }

    // chairs check: never more than W seated
    if (s->seated > s->max_seated)
        s->max_seated = s->seated;
    if (s->seated > s->cfg.chairs)
        s->chair_overflows++;

    unlock_stats(s);
}

// a mechanic is going to sleep
void track_mechanic_sleeps(shop_t *s)
{
    lock_stats(s);
    add_idle_time(s);
    if (s->cfg.mode == MODE_SEM && s->stored_wakeups > 0)
        s->stored_wakeups--;        // a stored post: it will not really sleep
    else
        s->idle_mechs++;
    unlock_stats(s);
}

// a mechanic woke up by itself (end of a nap, or the watchdog)
void track_mechanic_wakes_itself(shop_t *s)
{
    lock_stats(s);
    add_idle_time(s);
    if (s->idle_mechs > 0)
        s->idle_mechs--;
    unlock_stats(s);
}

// a mechanic called this ticket
void track_claim(shop_t *s, int ticket)
{
    lock_stats(s);
    add_idle_time(s);
    s->tickets[ticket].serve_count++;            // served_once check
    if (s->tickets[ticket].unsignalled) {
        s->tickets[ticket].unsignalled = 0;
        s->unsignalled--;
    }
    unlock_stats(s);
}

// a customer gave up (only in nosync)
void track_gave_up(shop_t *s, int ticket)
{
    lock_stats(s);
    add_idle_time(s);
    if (s->tickets[ticket].unsignalled) {
        s->tickets[ticket].unsignalled = 0;
        s->unsignalled--;
    }
    unlock_stats(s);
}

// someone enters (+1) or leaves (-1) the payment terminal
void track_terminal(shop_t *s, int change)
{
    lock_stats(s);
    s->at_terminal += change;
    if (s->at_terminal > 1)                      // terminal check
        s->terminal_overlaps++;
    unlock_stats(s);
}

// the shop closes: nobody counts as "sleeping while waiting" any more
void track_close(shop_t *s)
{
    lock_stats(s);
    add_idle_time(s);
    s->idle_mechs = 0;
    unlock_stats(s);
}
