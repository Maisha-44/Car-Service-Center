// monitor.c
// Monitor built from semaphores (Silberschatz 6.7, Hoare style).
// Owner: Member 3
//
//   mutex      - only one process may run inside the monitor
//   next       - a process that called cond_signal() waits here until the
//                woken process leaves the monitor or waits again
//   next_count - how many processes are waiting on next
//
// Because the woken process runs immediately ("signal and wait"), nobody
// can change the shared data before it continues. That is why the shop
// code can use "if" instead of "while" around cond_wait().

#include "common.h"

#include <stdio.h>
#include <stdlib.h>

static void make_shared_sem(sem_t *sem, unsigned start_value)
{
    if (sem_init(sem, 1, start_value) != 0) {   // 1 = shared between processes
        perror("sem_init (monitor)");
        exit(1);
    }
}

void mon_init(monitor_t *m)
{
    make_shared_sem(&m->mutex, 1);
    make_shared_sem(&m->next, 0);
    m->next_count = 0;
}

void cond_init(cond_t *c)
{
    make_shared_sem(&c->sem, 0);
    c->count = 0;
}

// first line of every monitor procedure
void mon_enter(monitor_t *m)
{
    P(&m->mutex);
    g_ops.mon_enter++;
}

// last line of every monitor procedure.
// A waiting signaller gets the monitor before any new process.
void mon_leave(monitor_t *m)
{
    g_ops.mon_leave++;
    if (m->next_count > 0)
        V(&m->next);
    else
        V(&m->mutex);
}

// Give up the monitor and sleep until someone signals c.
// We are counted in c->count BEFORE we let others in, so a signal can
// never be missed.
void cond_wait(monitor_t *m, cond_t *c)
{
    g_ops.cond_wait++;
    c->count++;

    if (m->next_count > 0)
        V(&m->next);       // let a waiting signaller continue
    else
        V(&m->mutex);      // or open the monitor for everybody

    P(&c->sem);            // sleep here
    c->count--;            // we are inside the monitor again
}

// Wake one process waiting on c. If nobody is waiting, nothing happens
// (unlike a semaphore, a signal is NOT remembered).
void cond_signal(monitor_t *m, cond_t *c)
{
    g_ops.cond_signal++;
    if (c->count > 0) {
        m->next_count++;
        V(&c->sem);        // wake the waiter, it runs now
        P(&m->next);       // we wait until it gives the monitor back
        m->next_count--;
    }
}

void mon_destroy(monitor_t *m)
{
    sem_destroy(&m->mutex);
    sem_destroy(&m->next);
}

void cond_destroy(cond_t *c)
{
    sem_destroy(&c->sem);
}
