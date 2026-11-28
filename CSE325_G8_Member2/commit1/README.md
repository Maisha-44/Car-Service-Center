# CSE325 Group 8 — Car Service Center

**Sleeping barber with several mechanics, FIFO fairness and a shared cashier**
CSE325 Operating Systems, East West University, Fall 2026.

A car service center has **M mechanics**, a waiting area with **W chairs** and **one payment terminal**.
Customers arrive at random. A customer **balks** (leaves) if all chairs are taken. Otherwise they take a
**numbered ticket** and sit. A mechanic with no customer **sleeps** and must be woken. Tickets are served
**in order**. After the service, the mechanic takes the payment at the single terminal, which only one
mechanic can use at a time.

The program is written in C11. Every worker is a **process** (`fork()`), and the processes communicate through
**POSIX shared memory**, **unnamed POSIX semaphores** (inside the shared memory) and an **anonymous pipe**.
It does not use pthreads. The problem is solved twice: once with **semaphores** and once with a **monitor**
that we built from semaphores.

---

## Team contributions (equal: 1/3 each)

Every member wrote 6 source files and about 786 lines of code (33.3 % each). Each member
committed their own files from their own GitHub account (see the commit history).
Names, student IDs and GitHub usernames are listed on the title page of the report.

| Member | Part | Files | Lines |
|---|---|---|---|
| Member 1 | Coordinator, IPC and build system | `include/common.h`, `src/args.c`, `src/main.c`, `src/ipc.c`, `src/generator.c`, `Makefile` | 786 |
| Member 2 | Semaphore solution, nosync and buggy_wakeup baselines, processes, experiments | `include/shop.h`, `src/shop_sem.c`, `src/shop_nosync.c`, `src/customer.c`, `src/mechanic.c`, `scripts/run_experiments.sh` | 786 |
| Member 3 | Monitor library, monitor solution, statistics, CHECK lines, CSV | `include/monitor.h`, `src/monitor.c`, `src/shop_monitor.c`, `include/stats.h`, `src/stats.c`, `src/report.c` | 786 |

---

## Build, run, test

```bash
make          # builds ./service_center with gcc -Wall -Wextra -O0 -g (zero warnings)
make run      # short verbose demo of the semaphore mode (30 customers)
make test     # every correct mode (sem, monitor) once - prints only CHECK lines, all PASS
make clean    # removes the binary, *.o and leftover /dev/shm/cse325_g8_* objects
./scripts/run_experiments.sh          # experiments E1..E5 -> results/*.csv  (about 3 minutes)
./scripts/run_experiments.sh E2       # only one experiment
```

Requirements: Linux or WSL2, `gcc`, `make`, `bash`, `awk`.

---

## Command-line options

| Option | Meaning | Default |
|---|---|---|
| `--mode=NAME` | `nosync`, `buggy_wakeup`, `sem` or `monitor` | `sem` |
| `--mechanics=M` | number of mechanics (1..16) | 3 |
| `--chairs=W` | number of waiting chairs (0..64) | 4 |
| `--customers=N` | number of customers (1..20000) | 500 |
| `--items=N` | same as `--customers` (a customer is one work item) | |
| `--seconds=T` | stop creating customers after T seconds (0 = no limit) | 0 |
| `--gap-ms=g` | mean time between arrivals in ms; each gap is uniform in [0, 2g] | 1.5 (so 0–3 ms) |
| `--fifo=0/1` | monitor mode: 1 = serve in ticket order, 0 = any waiting customer | 1 |
| `--seed=S` | random seed (arrival gaps and service times) | 325 |
| `--csv=FILE` | append one result row to FILE (a header is written if FILE is new) | none |
| `--verbose` | print every event (for demos only, it slows the run) | off |
| `--experiment=E --param-name=P --param-value=V --run=R` | labels for the CSV row (used by the script) | |
| `--help` | usage message (unknown options also print it) | |

The service time is 3–6 ms and the payment takes 1 ms. Both are constants in `include/common.h`.

### Modes

| Mode | What it does |
|---|---|
| `nosync` | Same work with **no mutex**. Mechanics and customers poll the shared counters. This is the baseline that shows synchronization is needed (double services, lost tickets, idle mechanics). |
| `buggy_wakeup` | Semaphores, but a mechanic checks the waiting count **outside the mutex** before it sleeps. This reproduces the lost wake-up, and `--verbose` prints `LOST WAKE-UP` lines. |
| `sem` | The correct semaphore solution: the sleeping barber extended to M mechanics, FIFO tickets and the payment terminal. |
| `monitor` | The correct monitor solution (`get_service`, `next_customer`, `pay`), using the monitor library in `src/monitor.c`. `--fifo=0` lets any waiting customer be taken, for comparison. |

### Self-checks (printed in every run)

| CHECK | PASS when |
|---|---|
| `served_once` | each ticket was called by exactly one mechanic, and no two customers got the same ticket |
| `fifo` | order violations = 0 (service starts in ticket order) |
| `chairs` | at most W customers were ever seated |
| `idle_while_waiting` | total time a mechanic slept while a customer waited is under 1 ms |
| `accounting` | served + balked = N |
| `terminal` | never two mechanics at the payment terminal (extra check for S5) |

The program exits with status 1 if a CHECK fails. With `--fifo=0` the fifo CHECK fails on purpose, and that failure is not counted.

---

## Sample output

```text
$ ./service_center --mode=sem
Car Service Center: mode=sem M=3 W=4 N=500 gap=1.50 ms seed=325

===== Car Service Center | mode=sem | M=3 W=4 N=500 gap=1.50 ms seed=325 =====
elapsed              : 0.814 s
served / balked      : 398 / 102   (balk rate 20.4 %)
lost tickets         : 0
throughput           : 489.0 customers/s
wait avg / max       : 6.031 / 12.178 ms
mechanic utilisation : 99.5 %
terminal wait        : 82.880 ms total, 0.208 ms per payment
order violations     : 0
double services      : 0
idle-while-waiting   : 0.000 ms
sem ops              : 6586 (16.5 per served customer); mon_enter 0, cond_wait 0, cond_signal 0
CHECK served_once: PASS
CHECK fifo: PASS
CHECK chairs: PASS
CHECK idle_while_waiting: PASS
CHECK accounting: PASS
CHECK terminal: PASS
```

The exact numbers depend on the machine.

---

## Repository layout

```text
CSE325_G8_service_center/
|-- .gitignore               binaries, *.o, editor files
|-- Makefile                 make | make run | make test | make clean
|-- README.md                this file
|-- include/common.h         shared structs (shop_t, ticket_t, result_t), constants, IPC names   [M1]
|-- include/monitor.h        monitor library interface                                            [M3]
|-- include/shop.h           shop operations of every mode + chair helpers                        [M2]
|-- include/stats.h          timing, logging, tracking, report interface                          [M3]
|-- src/main.c               coordinator: IPC, fork, pipe, SIGINT, shutdown                       [M1]
|-- src/args.c               command line options and usage message                               [M1]
|-- src/ipc.c                create / destroy shm + semaphores + monitor; counted P/V             [M1]
|-- src/generator.c          customer generator process: forks and reaps customers                [M1]
|-- src/customer.c           customer process: get service, send record through the pipe          [M2]
|-- src/mechanic.c           mechanic process: next customer, service, pay, finish                [M2]
|-- src/shop_sem.c           semaphore solution + buggy_wakeup                                    [M2]
|-- src/shop_nosync.c        nosync baseline                                                      [M2]
|-- src/monitor.c            monitor library from semaphores (Hoare, signal-and-wait)             [M3]
|-- src/shop_monitor.c       monitor solution                                                     [M3]
|-- src/stats.c              timing, verbose log, invariant tracking                              [M3]
|-- src/report.c             statistics, CHECK lines, CSV row                                     [M3]
|-- scripts/run_experiments.sh   runs E1-E5, writes results/*.csv + median/min-max summaries      [M2]
|-- results/                 E1.csv ... E5.csv (+ *_summary.csv, machine.txt)
`-- report/                  CSE325_G8_report.pdf and screenshots/ (deliverable D2)
```

`src/<role>.c` from the brief is split into `generator.c`, `customer.c` and `mechanic.c`. The synchronization code
of each mode is kept in its own file (`shop_*.c`) so the lines of code of the semaphore and monitor parts can be
compared in E5.

---

## Processes and IPC objects

```text
                        coordinator (main.c)
          creates shm + semaphores + monitor + pipe, then forks
            |                                     |
    M x mechanic (mechanic.c)           customer generator (generator.c)
            |                                     |  fork() per arrival
            |                              N x customer (customer.c)
            |          shared memory "/cse325_g8_shop"       |
            +------->  chairs, tickets, counters,  <---------+
                       semaphores, monitor
    customers --- result_t records ---> anonymous pipe ---> coordinator
```

| IPC object | Mechanism | Created by | Used by | Removed by |
|---|---|---|---|---|
| `/cse325_g8_shop` | POSIX shared memory (`shm_open` + `mmap`) | coordinator, before fork | all processes | coordinator (`shm_unlink`), also on Ctrl+C |
| `mutex` (1), `customers` (0) | unnamed POSIX semaphores in shm, `pshared=1` | coordinator | customers, mechanics | coordinator (`sem_destroy`) |
| `seat[i]` (0) | one semaphore per chair | coordinator | customer on chair i, the mechanic that calls it | coordinator |
| `done[m]`, `left[m]` (0) | one pair per mechanic | coordinator | mechanic m and its current customer | coordinator |
| `terminal` (1) | semaphore | coordinator | mechanics | coordinator |
| monitor `mon` + conditions | `monitor_t`/`cond_t` (semaphores) in shm | coordinator | monitor mode | coordinator |
| `stat_lock` (1) | semaphore, instrumentation only | coordinator | the `track_*` helpers | coordinator |
| result pipe | `pipe()` | coordinator | customers write, coordinator reads | closed by every process |

After any run, `ls /dev/shm` and `ipcs` show none of our objects. `make clean` also removes leftovers.
