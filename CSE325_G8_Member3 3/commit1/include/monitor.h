// monitor.h
// A small monitor library made only from POSIX semaphores.
// Owner: Member 3
//
// Built the way Silberschatz shows it in Section 6.7 (Hoare monitor,
// "signal and wait"):
//   - only one process can be inside the monitor at a time
//   - when a process signals a waiting process, the waiting process runs
//     right away and the signaller waits on 'next' until it can go on
//
// monitor_t and cond_t must be placed in shared memory and initialised
// before fork(), because their semaphores are shared between processes.

#ifndef MONITOR_H
#define MONITOR_H

#include <semaphore.h>

typedef struct {
    sem_t mutex;      // starts at 1: one process inside the monitor
    sem_t next;       // starts at 0: signallers wait here
    int   next_count; // how many processes wait on next
} monitor_t;

typedef struct {
    sem_t sem;        // starts at 0: processes waiting on this condition
    int   count;      // how many processes wait on it
} cond_t;

void mon_init(monitor_t *m);
void mon_enter(monitor_t *m);
void mon_leave(monitor_t *m);

void cond_init(cond_t *c);
void cond_wait(monitor_t *m, cond_t *c);
void cond_signal(monitor_t *m, cond_t *c);

// called once at the end by the coordinator
void mon_destroy(monitor_t *m);
void cond_destroy(cond_t *c);

#endif
