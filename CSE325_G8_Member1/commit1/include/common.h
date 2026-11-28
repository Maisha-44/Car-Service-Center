// common.h
// Shared definitions used by every file of the project.
// Owner: Member 1
//
// All data that the processes share is kept in ONE struct (shop_t).
// The coordinator puts this struct in POSIX shared memory before it
// calls fork(), so every child process sees the same copy.

#ifndef COMMON_H
#define COMMON_H

#include <semaphore.h>
#include <sys/types.h>
#include "monitor.h"

// ---------------- names and limits ----------------
#define GROUP_ID       8
#define SHM_NAME       "/cse325_g8_shop"   // shows up as /dev/shm/cse325_g8_shop

#define MAX_MECHANICS  16
#define MAX_CHAIRS     64
#define MAX_CUSTOMERS  20000

// ---------------- times in milliseconds ----------------
#define SERVICE_MIN_MS 3.0     // one service takes 3 to 6 ms
#define SERVICE_MAX_MS 6.0
#define PAYMENT_MS     1.0     // using the payment terminal takes 1 ms

// only for mode nosync (no blocking, we poll instead)
#define POLL_MS        0.2     // short nap between two checks
#define LOST_AFTER_MS  1000.0  // a customer who is never called gives up

// only for mode buggy_wakeup
#define RACE_WINDOW_MS 0.2     // small pause that makes the bug easy to see
#define WATCHDOG_MS    10.0    // a sleeping mechanic checks again after this

// ---------------- the four modes ----------------
typedef enum {
    MODE_NOSYNC = 0,   // no locks at all (broken on purpose)
    MODE_BUGGY,        // semaphores, but with the lost wake-up bug
    MODE_SEM,          // correct solution with semaphores
    MODE_MONITOR       // correct solution with our monitor
} run_mode_t;

// ---------------- command line options ----------------
typedef struct {
    run_mode_t mode;
    int      mechanics;      // M
    int      chairs;         // W
    int      customers;      // N
    double   gap_ms;         // average time between two arrivals
    double   seconds;        // 0 means no time limit
    unsigned seed;
    int      fifo;           // monitor mode: 1 = ticket order, 0 = any order
    int      verbose;
    char     csv[256];       // empty string means: do not write a CSV row
    char     experiment[32]; // the next four are only labels for the CSV
    char     param_name[32];
    char     param_value[32];
    int      run;
} config_t;

// how many semaphore / monitor operations a process did (used in E5)
typedef struct {
    long sem_wait, sem_post;
    long mon_enter, mon_leave;
    long cond_wait, cond_signal;
} op_count_t;

// state of one waiting chair
enum { SLOT_FREE = 0, SLOT_WAITING, SLOT_CALLED };

// one record per ticket, kept in shared memory
typedef struct {
    int    slot;          // chair the customer sat on
    int    mechanic;      // mechanic who called this ticket (-1 = nobody)
    int    serve_count;   // how many mechanics called it (must be 1)
    int    unsignalled;   // used by the idle_while_waiting check
    int    finished;      // 1 when service and payment are done
    double start_ms;      // time the ticket was called
    double end_ms;        // time the payment was finished
} ticket_t;

// the record every customer sends to the coordinator through the pipe
typedef struct {
    int    customer_id;
    int    ticket;        // -1 if the customer balked
    int    balked;
    int    lost;          // 1 if the customer gave up (only in nosync)
    int    mechanic;
    double arrival_ms, start_ms, end_ms;
    op_count_t ops;
} result_t;

// ---------------- everything in shared memory ----------------
typedef struct {
    config_t cfg;              // copy of the options
    double   t0_ms;            // time when the run started

    // shop state (protected by mutex, or by the monitor)
    int seated;                // chairs in use
    int waiting;               // seated customers that are not called yet
    int next_ticket;           // next ticket number to give out
    int sleeping;              // buggy_wakeup: mechanics that said "I sleep"
    int terminal_busy;         // monitor / nosync: terminal in use
    int closing;               // set by the coordinator at the end
    int generated;             // how many customers were created
    int slot_state[MAX_CHAIRS];
    int slot_ticket[MAX_CHAIRS];

    // semaphores of the semaphore solution
    sem_t mutex;               // 1: protects the shop state
    sem_t customers;           // 0: counts waiting customers
    sem_t terminal;            // 1: the payment terminal
    sem_t seat[MAX_CHAIRS];    // 0: the customer on chair i waits here
    sem_t done[MAX_MECHANICS]; // 0: mechanic tells its customer "done"
    sem_t left[MAX_MECHANICS]; // 0: customer tells the mechanic "I left"

    // monitor solution
    monitor_t mon;
    cond_t customer_waiting;            // mechanics sleep here
    cond_t terminal_free;               // mechanics wait for the terminal
    cond_t my_turn[MAX_CHAIRS];         // customer on chair i waits here
    cond_t job_done[MAX_MECHANICS];     // customer waits for its car

    // numbers each mechanic writes at the end (only into its own entry)
    double     busy_ms[MAX_MECHANICS];
    double     term_wait_ms[MAX_MECHANICS];
    int        jobs[MAX_MECHANICS];
    op_count_t mech_ops[MAX_MECHANICS];
    op_count_t coord_ops;

    // only for measuring the CHECK lines, not part of the solution
    sem_t  stat_lock;
    int    idle_mechs;         // mechanics asleep that nobody woke up
    int    unsignalled;        // waiting customers that nobody signalled
    int    stored_wakeups;     // posts on 'customers' not used yet
    double idle_last_ms, idle_total_ms;
    int    max_seated, chair_overflows;
    int    at_terminal, terminal_overlaps;

    ticket_t tickets[MAX_CUSTOMERS];
} shop_t;

// ---------------- ipc.c (Member 1) ----------------
extern op_count_t g_ops;                 // counters of this process
shop_t *ipc_create(const config_t *cfg);
void    ipc_destroy(shop_t *s);
void    ipc_remove_stale(void);
void    P(sem_t *s);                     // sem_wait + count it
void    V(sem_t *s);                     // sem_post + count it
int     P_timed(sem_t *s, double ms);    // 0 = got it, -1 = timeout
int     P_try(sem_t *s);                 // 0 = got it, -1 = busy

// ---------------- args.c (Member 1) ----------------
const char *mode_name(run_mode_t m);
void parse_args(int argc, char **argv, config_t *c);

// ---------------- one function per process role ----------------
void generator_main(shop_t *s, int write_fd);         // generator.c
void customer_main(shop_t *s, int id, int write_fd);  // customer.c
void mechanic_main(shop_t *s, int id);                // mechanic.c

#endif
