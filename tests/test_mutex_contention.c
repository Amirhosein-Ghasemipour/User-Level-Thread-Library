#include <stdio.h>
#include "sync.h"
#include "uthread.h"

#define THREADS 20
#define INCREMENTS 10000
#define EXPECTED_TOTAL (THREADS * INCREMENTS)

// ANSI Color Codes
#define COLOR_RESET   "\033[0m"
#define COLOR_HEADER  "\033[1;33m"
#define COLOR_BOLD    "\033[1m"
#define COLOR_PASS    "\033[1;32m"
#define COLOR_FAIL    "\033[1;31m"

static mutex_t counter_mutex;
static long counter = 0;

static void counter_worker(void *arg) {
    int i;
    (void)arg;
    for (i = 0; i < INCREMENTS; i++) {
        if (mutex_lock(&counter_mutex) != 0) thread_exit();
        if ((i % 250) == 0) (void)thread_yield();
        
        counter++;
        
        if (mutex_unlock(&counter_mutex) != 0) thread_exit();
        if ((i % 50) == 0) (void)thread_yield();
    }
}

int main(void) {
    thread_t tids[THREADS];
    unsigned long long contentions;
    int pass, i;
    
    printf("\n%s========================== MUTEX CONTENTION STRESS TEST ==========================%s\n", COLOR_HEADER, COLOR_RESET);
    printf("Running with %d threads, each incrementing %d times...\n", THREADS, INCREMENTS);

    if (thread_libinit(5, 1) != 0) {
        printf("%s[FAIL] Failed to initialize thread library.%s\n", COLOR_FAIL, COLOR_RESET);
        return 1;
    }
    thread_log_enabled(0);
    
    if (mutex_init(&counter_mutex) != 0) {
        printf("%s[FAIL] Mutex initialization failed.%s\n", COLOR_FAIL, COLOR_RESET);
        thread_libshutdown();
        return 1;
    }
    
    for (i = 0; i < THREADS; i++) {
        if (thread_create(&tids[i], counter_worker, NULL) != 0) {
            printf("%s[FAIL] Thread creation failed.%s\n", COLOR_FAIL, COLOR_RESET);
            thread_libshutdown();
            return 1;
        }
    }
    
    for (i = 0; i < THREADS; i++) {
        if (thread_join(tids[i]) != 0) {
            printf("%s[FAIL] Thread join failed.%s\n", COLOR_FAIL, COLOR_RESET);
            thread_libshutdown();
            return 1;
        }
    }
    
    contentions = mutex_contentions(&counter_mutex);
    pass = (counter == EXPECTED_TOTAL && contentions > 0);

    printf("----------------------------------------------------------------------------------\n");
    printf("%-25s : %s%d%s\n", "Expected Final Counter", COLOR_BOLD, EXPECTED_TOTAL, COLOR_RESET);
    printf("%-25s : %s%ld%s\n", "Actual Final Counter", COLOR_BOLD, counter, COLOR_RESET);
    printf("%-25s : %llu\n", "Total Mutex Contentions", contentions);
    printf("----------------------------------------------------------------------------------\n");

    if (pass) {
        printf("%s[RESULT] PASS - Counter exactly matches expected bounds!%s\n\n", COLOR_PASS, COLOR_RESET);
    } else {
        printf("%s[RESULT] FAIL - Race condition detected or missing contentions.%s\n\n", COLOR_FAIL, COLOR_RESET);
    }
    
    thread_libshutdown();
    return pass ? 0 : 1;
}