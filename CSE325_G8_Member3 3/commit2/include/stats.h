// stats.h
// Time, verbose printing, checking the rules, and the final report.
// Owner: Member 3

#ifndef STATS_H
#define STATS_H

#include "common.h"

// time helpers
double now_ms(void);                    // monotonic clock in ms
double shop_time(const shop_t *s);      // ms since the run started
void   sleep_ms(double ms);
double random_between(unsigned *seed, double lo, double hi);

// prints one line, but only with --verbose
void vlog(const shop_t *s, const char *fmt, ...);

// bookkeeping for the CHECK lines, called by the shop code at the
// important moments (sit, sleep, call a ticket, use the terminal)
void track_seated(shop_t *s, int ticket);
void track_mechanic_sleeps(shop_t *s);
void track_mechanic_wakes_itself(shop_t *s);
void track_claim(shop_t *s, int ticket);
void track_gave_up(shop_t *s, int ticket);
void track_terminal(shop_t *s, int change);   // +1 enter, -1 leave
void track_close(shop_t *s);

// report.c: prints the summary and CHECK lines, writes the CSV row,
// and returns how many CHECKs failed
int stats_report(shop_t *s, const result_t *res, int n, double elapsed_ms);

#endif
