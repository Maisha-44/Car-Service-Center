// report.c - the final report: statistics, CHECK lines, CSV row.
// Owner: Member 3
// stats_report() is called once by the coordinator at the end: compute
// the numbers, print them with the CHECK lines, append one CSV row.

#include "common.h"
#include "stats.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef struct {     // all numbers of one run, in one place
    int served, balked, lost, payments;
    int double_served, never_served, dup_tickets, order_violations, fifo_required;
    double avg_wait, max_wait, busy, term_wait, util, elapsed_s, throughput;
    op_count_t ops;
    long sem_ops;
    double ops_per_item;
    int accounting_diff, violations;
} summary_t;

static void add_ops(op_count_t *sum, const op_count_t *x)   // sum += x
{
    sum->sem_wait += x->sem_wait;
    sum->sem_post += x->sem_post;
    sum->mon_enter += x->mon_enter;
    sum->mon_leave += x->mon_leave;
    sum->cond_wait += x->cond_wait;
    sum->cond_signal += x->cond_signal;
}

// used by qsort: order customers by the time their service started
static int by_start_time(const void *a, const void *b)
{
    const result_t *x = a, *y = b;
    if (x->start_ms != y->start_ms)
        return (x->start_ms < y->start_ms) ? -1 : 1;
    return x->ticket - y->ticket;
}

static void compute_summary(shop_t *s, const result_t *res, int n,
                            double elapsed_ms, summary_t *sum)
{
    const config_t *c = &s->cfg;
    memset(sum, 0, sizeof(*sum));

    // 1. customers: served, balked, lost, waiting times
    result_t *served = malloc(sizeof(result_t) * (n > 0 ? n : 1));
    double total_wait = 0;
    for (int i = 0; i < n; i++) {
        add_ops(&sum->ops, &res[i].ops);
        if (res[i].balked) {
            sum->balked++;
        } else if (res[i].lost) {
            sum->lost++;
        } else {
            double wait = res[i].start_ms - res[i].arrival_ms;
            total_wait += wait;
            if (wait > sum->max_wait)
                sum->max_wait = wait;
            served[sum->served] = res[i];
            sum->served++;
        }
    }
    if (sum->served > 0)
        sum->avg_wait = total_wait / sum->served;

    // 2. served_once: every ticket called once, no ticket given twice
    int issued = s->next_ticket;
    if (issued > MAX_CUSTOMERS)
        issued = MAX_CUSTOMERS;
    int *owners = calloc(issued > 0 ? issued : 1, sizeof(int));
    for (int i = 0; i < n; i++) {
        if (res[i].ticket >= 0 && res[i].ticket < issued)
            owners[res[i].ticket]++;
    }
    for (int t = 0; t < issued; t++) {
        if (s->tickets[t].serve_count > 1) sum->double_served++;
        if (s->tickets[t].serve_count == 0) sum->never_served++;
        if (owners[t] > 1) sum->dup_tickets++;
    }
    free(owners);

    // 3. fifo: sorted by start time, ticket numbers must only go up
    qsort(served, sum->served, sizeof(result_t), by_start_time);
    int highest = -1;
    for (int i = 0; i < sum->served; i++) {
        if (served[i].ticket < highest)
            sum->order_violations++;     // started after a later ticket
        else
            highest = served[i].ticket;
    }
    free(served);
    sum->fifo_required = !(c->mode == MODE_MONITOR && c->fifo == 0);

    // 4. mechanics and terminal
    for (int m = 0; m < c->mechanics; m++) {
        sum->busy += s->busy_ms[m];
        sum->term_wait += s->term_wait_ms[m];
        sum->payments += s->jobs[m];
        add_ops(&sum->ops, &s->mech_ops[m]);
    }
    add_ops(&sum->ops, &s->coord_ops);

    sum->elapsed_s = elapsed_ms / 1000.0;
    if (elapsed_ms > 0) {
        sum->util = 100.0 * sum->busy / (elapsed_ms * c->mechanics);
        sum->throughput = sum->served / sum->elapsed_s;
    }
    sum->sem_ops = sum->ops.sem_wait + sum->ops.sem_post;
    if (sum->served > 0)
        sum->ops_per_item = (double)sum->sem_ops / sum->served;
    sum->accounting_diff = s->generated - (sum->served + sum->balked);

    // 5. violations = number of times a rule was broken in this run
    sum->violations = sum->double_served + sum->never_served + sum->dup_tickets
                    + s->chair_overflows + s->terminal_overlaps
                    + abs(sum->accounting_diff);
    if (sum->fifo_required)
        sum->violations += sum->order_violations;
    if (s->idle_total_ms >= 1.0)
        sum->violations += 1;
}

static void print_summary(const shop_t *s, const summary_t *sum)
{
    const config_t *c = &s->cfg;
    int total = sum->served + sum->balked + sum->lost;
    double balk_rate = total ? 100.0 * sum->balked / total : 0.0;
    const char *fifo_text = (c->mode != MODE_MONITOR) ? "" : (c->fifo ? " fifo=1" : " fifo=0");

    printf("\n===== Car Service Center | mode=%s%s | M=%d W=%d N=%d gap=%.2f ms seed=%u =====\n",
           mode_name(c->mode), fifo_text, c->mechanics, c->chairs, s->generated,
           c->gap_ms, c->seed);
    printf("elapsed              : %.3f s\n", sum->elapsed_s);
    printf("served / balked      : %d / %d   (balk rate %.1f %%)\n",
           sum->served, sum->balked, balk_rate);
    printf("lost tickets         : %d\n", sum->lost);
    printf("throughput           : %.1f customers/s\n", sum->throughput);
    printf("wait avg / max       : %.3f / %.3f ms\n", sum->avg_wait, sum->max_wait);
    printf("mechanic utilisation : %.1f %%\n", sum->util);
    printf("terminal wait        : %.3f ms total, %.3f ms per payment\n", sum->term_wait,
           sum->payments ? sum->term_wait / sum->payments : 0.0);
    printf("order violations     : %d\n", sum->order_violations);
    printf("double services      : %d\n", sum->double_served);
    printf("idle-while-waiting   : %.3f ms\n", s->idle_total_ms);
    printf("sem ops              : %ld (%.1f per served customer); "
           "mon_enter %ld, cond_wait %ld, cond_signal %ld\n",
           sum->sem_ops, sum->ops_per_item, sum->ops.mon_enter,
           sum->ops.cond_wait, sum->ops.cond_signal);
}

// prints "CHECK name: PASS" or "CHECK name: FAIL (details)"
// and returns 1 if it failed
static int check(const char *name, int ok, const char *details)
{
    if (ok)
        printf("CHECK %s: PASS\n", name);
    else
        printf("CHECK %s: FAIL (%s)\n", name, details);
    return ok ? 0 : 1;
}

static int print_checks(const shop_t *s, const summary_t *sum)
{
    char d[160];
    int failed = 0;

    snprintf(d, sizeof(d), "%d tickets served twice, %d never served, %d duplicate tickets",
             sum->double_served, sum->never_served, sum->dup_tickets);
    failed += check("served_once",
                    sum->double_served == 0 && sum->never_served == 0 && sum->dup_tickets == 0, d);

    snprintf(d, sizeof(d), "%d order violations%s", sum->order_violations,
             sum->fifo_required ? "" : "; expected with --fifo=0");
    int fifo_failed = check("fifo", sum->order_violations == 0, d);
    if (sum->fifo_required)          // with --fifo=0 this FAIL is expected
        failed += fifo_failed;

    snprintf(d, sizeof(d), "max seated %d > W=%d, %d overflows",
             s->max_seated, s->cfg.chairs, s->chair_overflows);
    failed += check("chairs", s->chair_overflows == 0, d);

    snprintf(d, sizeof(d), "%.3f ms total >= 1 ms", s->idle_total_ms);
    failed += check("idle_while_waiting", s->idle_total_ms < 1.0, d);

    snprintf(d, sizeof(d), "served %d + balked %d = %d, but N = %d (%d lost)",
             sum->served, sum->balked, sum->served + sum->balked, s->generated, sum->lost);
    failed += check("accounting", sum->accounting_diff == 0, d);

    snprintf(d, sizeof(d), "%d times two mechanics at the terminal", s->terminal_overlaps);
    failed += check("terminal", s->terminal_overlaps == 0, d);

    return failed;
}

// append one row to the CSV file (header first if the file is new)
static void write_csv(const shop_t *s, const summary_t *sum)
{
    const config_t *c = &s->cfg;
    if (c->csv[0] == '\0')
        return;

    struct stat st;
    int new_file = (stat(c->csv, &st) != 0 || st.st_size == 0);

    FILE *f = fopen(c->csv, "a");
    if (f == NULL) {
        perror(c->csv);
        return;
    }

    if (new_file)
        fprintf(f, "group,experiment,mode,param_name,param_value,run,elapsed_s,ops,"
                   "throughput_ops_s,avg_wait_ms,max_wait_ms,violations,"
                   "served,balked,order_violations,idle_while_waiting_ms,terminal_wait_ms,"
                   "balk_rate_pct,utilisation_pct,double_served,lost_tickets,"
                   "sem_ops,sem_ops_per_item,mon_enter,cond_wait,cond_signal,"
                   "mechanics,chairs,customers,gap_ms,fifo,seed\n");

    int total = sum->served + sum->balked;
    double balk_rate = total ? 100.0 * sum->balked / total : 0.0;

    // the first 12 columns are the same for every group
    fprintf(f, "%d,%s,%s,%s,%s,%d,%.4f,%d,%.2f,%.4f,%.4f,%d,",
            GROUP_ID, c->experiment, mode_name(c->mode), c->param_name, c->param_value,
            c->run, sum->elapsed_s, sum->served, sum->throughput, sum->avg_wait,
            sum->max_wait, sum->violations);
    // our own columns
    fprintf(f, "%d,%d,%d,%.4f,%.4f,%.2f,%.2f,%d,%d,%ld,%.2f,%ld,%ld,%ld,%d,%d,%d,%.2f,%d,%u\n",
            sum->served, sum->balked, sum->order_violations, s->idle_total_ms,
            sum->term_wait, balk_rate, sum->util, sum->double_served, sum->lost,
            sum->sem_ops, sum->ops_per_item, sum->ops.mon_enter, sum->ops.cond_wait,
            sum->ops.cond_signal, c->mechanics, c->chairs, c->customers, c->gap_ms,
            c->fifo, c->seed);
    fclose(f);
}

int stats_report(shop_t *s, const result_t *res, int n, double elapsed_ms)
{
    summary_t sum;
    compute_summary(s, res, n, elapsed_ms, &sum);
    print_summary(s, &sum);
    int failed = print_checks(s, &sum);
    write_csv(s, &sum);
    return failed;
}
