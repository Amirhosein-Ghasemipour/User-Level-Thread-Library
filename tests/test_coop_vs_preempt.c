#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "uthread.h"

#define WORKERS 6
#define ITERATIONS 12000000

// ANSI Color Codes
#define COLOR_RESET   "\033[0m"
#define COLOR_HEADER  "\033[1;34m"
#define COLOR_COL     "\033[1;36m"
#define COLOR_PASS    "\033[1;32m"
#define COLOR_FAIL    "\033[1;31m"

typedef struct {
    int cooperative;
    volatile unsigned long value;
} worker_arg_t;

typedef struct {
    double average_response_ms;
    double fairness_variance;
    double scheduler_ms;
    double thread_cpu_ms;
    int context_switches;
    unsigned long long preemptions;
    int ok;
} case_metrics_t;

static volatile unsigned long global_sink = 0;

static void busy_worker(void *arg) {
    worker_arg_t *worker = arg;
    unsigned long value = (unsigned long)(worker->cooperative + 1);
    int i;
    for (i = 0; i < ITERATIONS; i++) {
        value = value * 1664525ul + 1013904223ul + (unsigned long)i;
        if (worker->cooperative && (i % 20000) == 0) {
            (void)thread_yield();
        } else if (!worker->cooperative && (i % 20000) == 0) {
            thread_poll();
        }
    }
    if (worker->cooperative) {
        int i;
        for (i = 0; i < WORKERS; i++) {
            if ((i % 2) == 0) {
                (void)thread_yield();
            }
        }
    }
    worker->value = value;
    global_sink ^= value;
}

static double variance(const double *values, int count) {
    double mean = 0.0;
    double total = 0.0;
    int i;
    for (i = 0; i < count; i++) {
        mean += values[i];
    }
    mean /= (double)count;
    for (i = 0; i < count; i++) {
        double delta = values[i] - mean;
        total += delta * delta;
    }
    return total / (double)count;
}

static case_metrics_t run_case(int preemptive, int cooperative) {
    thread_t tids[WORKERS];
    worker_arg_t args[WORKERS];
    thread_stats_t stats[WORKERS];
    double cpu_values[WORKERS];
    case_metrics_t metrics;
    int i;
    memset(&metrics, 0, sizeof(metrics));
    
    if (thread_libinit(10, preemptive) != 0) return metrics;
    thread_log_enabled(0);
    
    for (i = 0; i < WORKERS; i++) {
        args[i].cooperative = cooperative;
        args[i].value = 0;
        if (thread_create(&tids[i], busy_worker, &args[i]) != 0) {
            thread_libshutdown();
            return metrics;
        }
    }
    for (i = 0; i < WORKERS; i++) {
        if (thread_join(tids[i]) != 0) {
            thread_libshutdown();
            return metrics;
        }
        if (thread_get_stats(tids[i], &stats[i]) != 0) {
            thread_libshutdown();
            return metrics;
        }
        metrics.average_response_ms += stats[i].response_time_ms;
        metrics.thread_cpu_ms += stats[i].cpu_time_ms;
        metrics.preemptions += stats[i].preemptions;
        cpu_values[i] = stats[i].cpu_time_ms;
    }
    metrics.average_response_ms /= (double)WORKERS;
    metrics.fairness_variance = variance(cpu_values, WORKERS);
    metrics.scheduler_ms = thread_scheduler_time_ms();
    metrics.context_switches = thread_total_context_switches();
    metrics.ok = metrics.context_switches > 0 && metrics.thread_cpu_ms > 0.0 && (!preemptive || metrics.preemptions > 0);
    thread_libshutdown();
    return metrics;
}

int main(void) {
    case_metrics_t cooperative = run_case(0, 1);
    case_metrics_t preemptive = run_case(1, 0);
    int pass = cooperative.ok && preemptive.ok && preemptive.context_switches > 0;
    
    printf("\n%s========================= COOPERATIVE VS PREEMPTIVE SCHEDULING =========================%s\n", COLOR_HEADER, COLOR_RESET);
    printf("%s%-13s | %-15s | %-15s | %-13s | %-15s | %-10s%s\n", COLOR_COL, "Mode", "Avg Resp (ms)", "Fairness Var", "Sched (ms)", "Context Swchs", "Preempts", COLOR_RESET);
    printf("--------------------------------------------------------------------------------------------\n");
    printf("%-13s | %-15.3f | %-15.6f | %-13.3f | %-15d | %-10llu\n", "Cooperative", cooperative.average_response_ms, cooperative.fairness_variance, cooperative.scheduler_ms, cooperative.context_switches, cooperative.preemptions);
    printf("%-13s | %-15.3f | %-15.6f | %-13.3f | %-15d | %-10llu\n", "Preemptive", preemptive.average_response_ms, preemptive.fairness_variance, preemptive.scheduler_ms, preemptive.context_switches, preemptive.preemptions);
    printf("--------------------------------------------------------------------------------------------\n");
    
    if (pass) {
        printf("%s[RESULT] TESTS PASSED SUCCESSFULLY%s\n\n", COLOR_PASS, COLOR_RESET);
    } else {
        printf("%s[RESULT] TESTS FAILED%s\n\n", COLOR_FAIL, COLOR_RESET);
    }
    
    return pass ? 0 : 1;
}