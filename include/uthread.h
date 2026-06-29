#ifndef UTHREAD_H
#define UTHREAD_H

typedef int thread_t;

typedef enum {
    THREAD_NEW = 0,
    THREAD_READY,
    THREAD_RUNNING,
    THREAD_BLOCKED,
    THREAD_TERMINATED
} thread_state_t;

typedef struct {
    int id;
    thread_state_t state;
    unsigned long long context_switches;
    unsigned long long yields;
    unsigned long long preemptions;
    double cpu_time_ms;
    double wait_time_ms;
    double turnaround_time_ms;
    double response_time_ms;
} thread_stats_t;

int thread_libinit(int quantum_ms, int preemptive);
void thread_libshutdown(void);
int thread_create(thread_t *tid, void (*func)(void *), void *arg);
void thread_exit(void);
int thread_yield(void);
int thread_join(thread_t tid);
thread_t thread_self(void);
int thread_set_quantum(int quantum_ms);
int thread_set_preemptive(int enabled);
void thread_poll(void);
int thread_get_stats(thread_t tid, thread_stats_t *stats);
int thread_total_context_switches(void);
double thread_scheduler_time_ms(void);
double thread_elapsed_ms(void);
const char *thread_state_name(thread_state_t state);
void thread_log_enabled(int enabled);
int thread_active_count(void);

#endif
