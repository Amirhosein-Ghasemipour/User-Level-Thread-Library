#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include "uthread.h"

#define WORKERS 8
#define ITERATIONS 18000000

// ANSI Color Codes
#define COLOR_RESET   "\033[0m"
#define COLOR_HEADER  "\033[1;35m"
#define COLOR_COL     "\033[1;36m"
#define COLOR_PASS    "\033[1;32m"
#define COLOR_FAIL    "\033[1;31m"

typedef struct {
    volatile unsigned long value;
} quantum_arg_t;

static volatile unsigned long quantum_sink = 0;

static uint64_t now_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return ((uint64_t)ts.tv_sec * 1000000000ull) + (uint64_t)ts.tv_nsec;
}

static void quantum_worker(void *arg) {
    quantum_arg_t *worker = arg;
    unsigned long value = 1;
    int i;
    for (i = 0; i < ITERATIONS; i++) {
        value = (value << 5) ^ (value >> 2) ^ (unsigned long)i;
        if ((i % 20000) == 0) {
            thread_poll();
        }
    }
    worker->value = value;
    quantum_sink ^= value;
}

static int run_quantum(int quantum_ms, double *throughput, double *latency, int *switches) {
    thread_t tids[WORKERS];
    quantum_arg_t args[WORKERS];
    uint64_t start_ns, end_ns;
    int i;
    
    if (thread_libinit(quantum_ms, 1) != 0) return 0;
    thread_log_enabled(0);
    
    for (i = 0; i < WORKERS; i++) {
        memset(&args[i], 0, sizeof(args[i]));
        if (thread_create(&tids[i], quantum_worker, &args[i]) != 0) {
            thread_libshutdown();
            return 0;
        }
    }
    start_ns = now_ns();
    for (i = 0; i < WORKERS; i++) {
        if (thread_join(tids[i]) != 0) {
            thread_libshutdown();
            return 0;
        }
    }
    end_ns = now_ns();
    
    *latency = end_ns >= start_ns ? (double)(end_ns - start_ns) / 1000000.0 : 0.0;
    *switches = thread_total_context_switches();
    *throughput = *latency > 0.0 ? ((double)WORKERS * 1000.0) / *latency : 0.0;
    
    thread_libshutdown();
    return *switches > 0 && *throughput > 0.0;
}

int main(void) {
    int pass = 1;
    double t5, t10, t50, l5, l10, l50;
    int s5, s10, s50;

    printf("\n%s============================= QUANTUM IMPACT ANALYSIS =============================%s\n", COLOR_HEADER, COLOR_RESET);
    printf("%s%-15s | %-25s | %-15s | %-15s%s\n", COLOR_COL, "Quantum (ms)", "Throughput (Threads/sec)", "Latency (ms)", "Context Swchs", COLOR_RESET);
    printf("-----------------------------------------------------------------------------------\n");

    pass &= run_quantum(5, &t5, &l5, &s5);
    printf("%-15d | %-25.3f | %-15.3f | %-15d\n", 5, t5, l5, s5);
    
    pass &= run_quantum(10, &t10, &l10, &s10);
    printf("%-15d | %-25.3f | %-15.3f | %-15d\n", 10, t10, l10, s10);
    
    pass &= run_quantum(50, &t50, &l50, &s50);
    printf("%-15d | %-25.3f | %-15.3f | %-15d\n", 50, t50, l50, s50);
    
    printf("-----------------------------------------------------------------------------------\n");

    if (pass) {
        printf("%s[RESULT] TESTS PASSED SUCCESSFULLY%s\n\n", COLOR_PASS, COLOR_RESET);
    } else {
        printf("%s[RESULT] TESTS FAILED%s\n\n", COLOR_FAIL, COLOR_RESET);
    }
    
    return pass ? 0 : 1;
}