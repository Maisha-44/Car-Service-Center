#!/usr/bin/env bash
# run_experiments.sh - runs experiments E1..E5 and writes results/*.csv
#
# CSE325 Group 8 - Car Service Center
# Owner: Member 2
#
# Usage:   ./scripts/run_experiments.sh            # all experiments
#          ./scripts/run_experiments.sh E2 E5      # only some
#          RUNS=7 ./scripts/run_experiments.sh     # more repetitions
#
# Every configuration is repeated RUNS times (default 5, the minimum the
# brief allows) with different seeds. --verbose is never used here.
# Output per experiment:
#   results/Ek.csv          one row per run (12 common columns + ours)
#   results/Ek_summary.csv  median, min and max per configuration (summarize below)
# plus results/machine.txt and results/E5_loc.csv.

# set -u: stop with an error if we use a variable that was never set
set -u
cd "$(dirname "$0")/.." || exit 1

BIN=./service_center
RUNS=${RUNS:-5}
OUT=results
mkdir -p "$OUT"

make -s || exit 1

# ---------- machine description (needed in the report) ----------
{
    echo "date:    $(date)"
    echo "cpu:     $(lscpu 2>/dev/null | grep 'Model name' | sed 's/.*: *//')"
    echo "cores:   $(nproc)"
    echo "memory:  $(free -h 2>/dev/null | awk '/Mem:/{print $2}')"
    echo "os:      $(. /etc/os-release 2>/dev/null; echo "${PRETTY_NAME:-unknown}")"
    echo "kernel:  $(uname -r)"
    echo "gcc:     $(gcc --version | head -1)"
    if grep -qi microsoft /proc/version 2>/dev/null; then echo "wsl2:    yes"; else echo "wsl2:    no"; fi
} > "$OUT/machine.txt"

# summarize FILE - prints the median, min and max of every configuration
# (one row per mode / fifo / parameter value). The report needs these.
summarize() {
    awk -F, '
    # insertion sort of v[1..n] (n is at most a few runs)
    function sort_values(n,    i, j, t) {
        for (i = 2; i <= n; i++) {
            t = v[i]; j = i - 1
            while (j >= 1 && v[j] > t) { v[j + 1] = v[j]; j-- }
            v[j + 1] = t
        }
    }
    function median(n) {
        if (n % 2 == 1) return v[(n + 1) / 2]
        return (v[n / 2] + v[n / 2 + 1]) / 2
    }
    
    NR == 1 {
        for (i = 1; i <= NF; i++) col[$i] = i
        nm = split("elapsed_s throughput_ops_s avg_wait_ms max_wait_ms violations " \
                   "balk_rate_pct utilisation_pct idle_while_waiting_ms terminal_wait_ms " \
                   "double_served lost_tickets order_violations sem_ops_per_item", metric, " ")
        next
    }
    
    {
        key = $col["mode"] ",fifo=" $col["fifo"] "," $col["param_name"] "," $col["param_value"]
        if (!(key in runs)) order[++nkeys] = key
        runs[key]++
        r = runs[key]
        for (m = 1; m <= nm; m++) val[key, m, r] = $col[metric[m]]
    }
    
    END {
        printf "mode,fifo,param_name,param_value,runs"
        for (m = 1; m <= nm; m++)
            printf ",%s_median,%s_min,%s_max", metric[m], metric[m], metric[m]
        printf "\n"
    
        for (k = 1; k <= nkeys; k++) {
            key = order[k]; n = runs[key]
            printf "%s,%d", key, n
            for (m = 1; m <= nm; m++) {
                for (r = 1; r <= n; r++) v[r] = val[key, m, r] + 0
                sort_values(n)
                printf ",%.3f,%.3f,%.3f", median(n), v[1], v[n]
            }
            printf "\n"
        }
    }' "$1"
}

# run_one EXPERIMENT PARAM_NAME PARAM_VALUE RUN  options...
run_one() {
    local exp=$1 pname=$2 pvalue=$3 run=$4
    shift 4
    $BIN "$@" --seed=$((325 + run)) --csv="$OUT/$exp.csv" \
         --experiment="$exp" --param-name="$pname" --param-value="$pvalue" \
         --run="$run" > /dev/null
}

start_exp() {
    rm -f "$OUT/$1.csv" "$OUT/$1_summary.csv"
    echo "=== $1: $2"
}

finish_exp() {
    summarize "$OUT/$1.csv" > "$OUT/$1_summary.csv"
    echo "    wrote $OUT/$1.csv and $OUT/$1_summary.csv"
}

# ---------- E1: why synchronisation? ----------
E1() {
    start_exp E1 "nosync vs buggy_wakeup vs sem"
    # default load, and a lighter load where mechanics are often idle
    # (a lost wake-up can only happen when a mechanic goes to sleep)
    for gap in 1.5 3; do
        for mode in nosync buggy_wakeup sem; do
            for run in $(seq 1 "$RUNS"); do
                run_one E1 gap_ms "$gap" "$run" --mode=$mode --gap-ms=$gap
            done
            echo "    $mode gap=$gap done"
        done
    done
    finish_exp E1
}

# ---------- E2: number of chairs ----------
E2() {
    start_exp E2 "W in {0,1,2,4,8,16}, sem and monitor"
    for mode in sem monitor; do
        for W in 0 1 2 4 8 16; do
            for run in $(seq 1 "$RUNS"); do
                run_one E2 chairs "$W" "$run" --mode=$mode --chairs=$W
            done
            echo "    $mode W=$W done"
        done
    done
    finish_exp E2
}

# ---------- E3: number of mechanics ----------
E3() {
    start_exp E3 "M in {1,2,3,4,6}"
    for mode in sem monitor; do
        for M in 1 2 3 4 6; do
            for run in $(seq 1 "$RUNS"); do
                run_one E3 mechanics "$M" "$run" --mode=$mode --mechanics=$M
            done
            echo "    $mode M=$M done"
        done
    done
    finish_exp E3
}

# ---------- E4: arrival rate ----------
E4() {
    start_exp E4 "mean gap in {0.5,1,1.5,2,3} ms"
    for gap in 0.5 1 1.5 2 3; do
        for run in $(seq 1 "$RUNS"); do
            run_one E4 gap_ms "$gap" "$run" --mode=sem --gap-ms=$gap
        done
        echo "    sem gap=$gap done"
    done
    finish_exp E4
    # load rho = lambda / (M * mu), lambda = 1/gap, 1/mu = 4.5 ms service + 1 ms payment
    echo "gap_ms,lambda_per_ms,rho" > "$OUT/E4_rho.csv"
    for gap in 0.5 1 1.5 2 3; do
        awk -v g=$gap 'BEGIN { printf "%s,%.3f,%.3f\n", g, 1/g, (1/g) / (3 / 5.5) }' >> "$OUT/E4_rho.csv"
    done
}

# ---------- E5: semaphores vs monitor ----------
E5() {
    start_exp E5 "sem vs monitor, default load and W=16"
    for W in 4 16; do
        for opts in "--mode=sem" "--mode=monitor --fifo=1" "--mode=monitor --fifo=0"; do
            for run in $(seq 1 "$RUNS"); do
                # shellcheck disable=SC2086
                run_one E5 chairs "$W" "$run" $opts --chairs=$W
            done
            echo "    $opts W=$W done"
        done
    done
    finish_exp E5
    # lines of code of the synchronisation part
    {
        echo "part,files,lines"
        echo "semaphore solution,src/shop_sem.c,$(wc -l < src/shop_sem.c)"
        echo "monitor solution,src/shop_monitor.c,$(wc -l < src/shop_monitor.c)"
        echo "monitor library,src/monitor.c include/monitor.h,$(cat src/monitor.c include/monitor.h | wc -l)"
    } > "$OUT/E5_loc.csv"
}

if [ $# -eq 0 ]; then
    set -- E1 E2 E3 E4 E5
fi
for e in "$@"; do
    case $e in
        E1|E2|E3|E4|E5) $e ;;
        *) echo "unknown experiment $e (use E1..E5)" >&2; exit 1 ;;
    esac
done
echo "All done. Results are in $OUT/"
