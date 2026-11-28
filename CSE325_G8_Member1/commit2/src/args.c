// args.c
// Reads the command line options into a config_t.
// Owner: Member 1
//
// Every option has the form --name=value (only --verbose and --help
// have no value). An unknown option prints the usage text and stops.

#include "common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *mode_name(run_mode_t m)
{
    if (m == MODE_NOSYNC)  return "nosync";
    if (m == MODE_BUGGY)   return "buggy_wakeup";
    if (m == MODE_SEM)     return "sem";
    if (m == MODE_MONITOR) return "monitor";
    return "?";
}

static void usage(const char *prog)
{
    fprintf(stderr,
        "Usage: %s [options]\n"
        "  --mode=NAME       nosync | buggy_wakeup | sem | monitor   (default sem)\n"
        "  --mechanics=M     number of mechanics, 1..%d               (default 3)\n"
        "  --chairs=W        waiting chairs, 0..%d                    (default 4)\n"
        "  --customers=N     customers to create, 1..%d            (default 500)\n"
        "  --items=N         same as --customers\n"
        "  --seconds=T       stop creating customers after T seconds  (default: no limit)\n"
        "  --gap-ms=g        average time between arrivals in ms (gap is 0..2g) (default 1.5)\n"
        "  --fifo=0|1        monitor mode: 1 = ticket order, 0 = any customer (default 1)\n"
        "  --seed=S          random seed                                (default 325)\n"
        "  --csv=FILE        add one result row to FILE\n"
        "  --verbose         print every event\n"
        "  --experiment=E --param-name=P --param-value=V --run=R   labels for the CSV row\n"
        "  --help            show this message\n",
        prog, MAX_MECHANICS, MAX_CHAIRS, MAX_CUSTOMERS);
}

// If arg looks like "--name=value", return value. Otherwise return NULL.
static const char *get_value(const char *arg, const char *name)
{
    size_t len = strlen(name);
    if (strncmp(arg, name, len) == 0 && arg[len] == '=')
        return arg + len + 1;
    return NULL;
}

void parse_args(int argc, char **argv, config_t *c)
{
    // default values
    memset(c, 0, sizeof(*c));
    c->mode = MODE_SEM;
    c->mechanics = 3;
    c->chairs = 4;
    c->customers = 500;
    c->gap_ms = 1.5;
    c->seed = 325;
    c->fifo = 1;
    strcpy(c->experiment, "demo");
    strcpy(c->param_name, "none");
    strcpy(c->param_value, "0");

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *v;

        if ((v = get_value(a, "--mode")) != NULL) {
            if (strcmp(v, "nosync") == 0)             c->mode = MODE_NOSYNC;
            else if (strcmp(v, "buggy_wakeup") == 0)  c->mode = MODE_BUGGY;
            else if (strcmp(v, "sem") == 0)           c->mode = MODE_SEM;
            else if (strcmp(v, "monitor") == 0)       c->mode = MODE_MONITOR;
            else {
                fprintf(stderr, "unknown mode '%s'\n", v);
                usage(argv[0]);
                exit(2);
            }
        }
        else if ((v = get_value(a, "--mechanics")) != NULL)   c->mechanics = atoi(v);
        else if ((v = get_value(a, "--chairs")) != NULL)      c->chairs = atoi(v);
        else if ((v = get_value(a, "--customers")) != NULL)   c->customers = atoi(v);
        else if ((v = get_value(a, "--items")) != NULL)       c->customers = atoi(v);
        else if ((v = get_value(a, "--seconds")) != NULL)     c->seconds = atof(v);
        else if ((v = get_value(a, "--gap-ms")) != NULL)      c->gap_ms = atof(v);
        else if ((v = get_value(a, "--fifo")) != NULL)        c->fifo = (atoi(v) != 0);
        else if ((v = get_value(a, "--seed")) != NULL)        c->seed = (unsigned)strtoul(v, NULL, 10);
        else if ((v = get_value(a, "--csv")) != NULL)         snprintf(c->csv, sizeof(c->csv), "%s", v);
        else if ((v = get_value(a, "--experiment")) != NULL)  snprintf(c->experiment, sizeof(c->experiment), "%s", v);
        else if ((v = get_value(a, "--param-name")) != NULL)  snprintf(c->param_name, sizeof(c->param_name), "%s", v);
        else if ((v = get_value(a, "--param-value")) != NULL) snprintf(c->param_value, sizeof(c->param_value), "%s", v);
        else if ((v = get_value(a, "--run")) != NULL)         c->run = atoi(v);
        else if (strcmp(a, "--verbose") == 0)                 c->verbose = 1;
        else if (strcmp(a, "--help") == 0) {
            usage(argv[0]);
            exit(0);
        }
        else {
            fprintf(stderr, "unknown option '%s'\n", a);
            usage(argv[0]);
            exit(2);
        }
    }

    // check that the numbers make sense
    if (c->mechanics < 1 || c->mechanics > MAX_MECHANICS ||
        c->chairs < 0 || c->chairs > MAX_CHAIRS ||
        c->customers < 1 || c->customers > MAX_CUSTOMERS ||
        c->gap_ms < 0 || c->seconds < 0) {
        fprintf(stderr, "option out of range\n");
        usage(argv[0]);
        exit(2);
    }
}
