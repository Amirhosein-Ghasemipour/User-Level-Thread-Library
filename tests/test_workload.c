#include <stdio.h>
#include "uthread.h"

#define CPU_THREADS 4
#define IO_THREADS 4
#define CPU_ITERATIONS 600000
#define IO_ITERATIONS 1500

// ANSI Color Codes
#define COLOR_RESET   "\033[0m"
#define COLOR_HEADER  "\033[1;36m"
#define COLOR_COL     "\033[1;33m"
#define COLOR_PASS    "\033[1;32m"
#define COLOR_FAIL    "\033[1;31m"

typedef struct {
    volatile unsigned long value;
} workload_arg_t;

static volatile unsigned long workload_sink = 0;

static void cpu_worker(void *arg) {
    workload_arg_t *worker = arg;
    unsigned long value = 3;
    int i;
    for (i = 0; i < CPU_ITERATIONS; i++) {
        value = value * 1103515245ul + 12345ul + (unsigned long)i;
        if ((i % 3000) == 0) thread_poll();
    }
    worker->value = value;
    workload_sink ^= value;
}

static void io_worker(void *arg) {
    workload_arg_t *worker = arg;
    unsigned long value = 7;
    int i;
    for (i = 0; i < IO_ITERATIONS; i++) {
        value += (unsigned long)i ^ (value << 1);
        (void)thread_yield();
    }
    worker->value = value;
    workload_sink ^= value;
}

int main(void) {
    thread_t cpu_tids[CPU_THREADS];
    thread_t io_tids[IO_THREADS];
    workload_arg_t cpu_args[CPU_THREADS];
    workload_arg_t io_args[IO_THREADS];
    double cpu_ms = 0.0;
    double io_ms = 0.0;
    int pass, i;
    
    if (thread_libinit(10, 1) != 0) {
        printf("%s[FAIL] Init Failed%s\n", COLOR_FAIL, COLOR_RESET);
        return 1;
    }
    thread_log_enabled(0);
    
    for (i = 0; i < CPU_THREADS; i++) {
        cpu_args[i].value = 0;
        if (thread_create(&cpu_tids[i], cpu_worker, &cpu_args[i]) != 0) return 1;
    }
    for (i = 0; i < IO_THREADS; i++) {
        io_args[i].value = 0;
        if (thread_create(&io_tids[i], io_worker, &io_args[i]) != 0) return 1;
    }
    
    for (i = 0; i < CPU_THREADS; i++) {
        thread_stats_t stats;
        if (thread_join(cpu_tids[i]) != 0 || thread_get_stats(cpu_tids[i], &stats) != 0) return 1;
        cpu_ms += stats.cpu_time_ms;
    }
    for (i = 0; i < IO_THREADS; i++) {
        thread_stats_t stats;
        if (thread_join(io_tids[i]) != 0 || thread_get_stats(io_tids[i], &stats) != 0) return 1;
        io_ms += stats.cpu_time_ms;
    }
    
    pass = cpu_ms > 0.0 && io_ms > 0.0 && thread_total_context_switches() > 0;
    
    printf("\n%s============================= WORKLOAD ANALYSIS =============================%s\n", COLOR_HEADER, COLOR_RESET);
    printf("%s%-15s | %-20s | %-20s%s\n", COLOR_COL, "Workload Type", "Total CPU Time (ms)", "Average CPU Time(ms)", COLOR_RESET);
    printf("-----------------------------------------------------------------------------\n");
    printf("%-15s | %-20.3f | %-20.3f\n", "CPU-Bound", cpu_ms, cpu_ms / (double)CPU_THREADS);
    printf("%-15s | %-20.3f | %-20.3f\n", "I/O-Bound", io_ms, io_ms / (double)IO_THREADS);
    printf("-----------------------------------------------------------------------------\n");
    printf("%-38s : %d\n", "Total Context Switches", thread_total_context_switches());
    printf("-----------------------------------------------------------------------------\n");

    if (pass) {
        printf("%s[RESULT] TESTS PASSED SUCCESSFULLY%s\n\n", COLOR_PASS, COLOR_RESET);
    } else {
        printf("%s[RESULT] TESTS FAILED%s\n\n", COLOR_FAIL, COLOR_RESET);
    }

    thread_libshutdown();
    return pass ? 0 : 1;
}