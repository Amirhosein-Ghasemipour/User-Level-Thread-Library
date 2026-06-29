#ifndef SCHEDULER_H
#define SCHEDULER_H

#include <stddef.h>
#include <stdint.h>
#include <ucontext.h>
#include "uthread.h"

#define UTHREAD_STACK_SIZE (1024u * 1024u)

typedef struct uthread uthread_t;

typedef struct thread_queue_node {
    uthread_t *thread;
    struct thread_queue_node *next;
} thread_queue_node_t;

typedef struct {
    thread_queue_node_t *head;
    thread_queue_node_t *tail;
    size_t length;
} thread_queue_t;

struct uthread {
    thread_t id;
    ucontext_t context;
    void *stack;
    size_t stack_size;
    thread_state_t state;
    void (*entry)(void *);
    void *arg;
    int joined;
    int is_main;
    int has_started;
    uint64_t created_ns;
    uint64_t first_run_ns;
    uint64_t finished_ns;
    uint64_t ready_since_ns;
    uint64_t last_scheduled_ns;
    uint64_t cpu_ns;
    uint64_t wait_ns;
    unsigned long long context_switches;
    unsigned long long yields;
    unsigned long long preemptions;
    thread_queue_t joiners;
};

extern uthread_t *scheduler_current_thread;

uint64_t scheduler_now_ns(void);
double scheduler_ns_to_ms(uint64_t ns);
int scheduler_init(int quantum_ms, int preemptive);
void scheduler_start_timer(void);
void scheduler_shutdown(void);
void scheduler_set_current(uthread_t *thread);
void scheduler_queue_init(thread_queue_t *queue);
int scheduler_queue_push(thread_queue_t *queue, uthread_t *thread);
uthread_t *scheduler_queue_pop(thread_queue_t *queue);
int scheduler_queue_empty(const thread_queue_t *queue);
void scheduler_queue_remove(thread_queue_t *queue, uthread_t *thread);
void scheduler_queue_clear(thread_queue_t *queue);
int scheduler_enqueue_ready(uthread_t *thread);
uthread_t *scheduler_dequeue_ready(void);
int scheduler_has_ready(void);
int scheduler_yield_current(int from_preemption);
int scheduler_block_current(thread_queue_t *wait_queue);
int scheduler_unblock_thread(uthread_t *thread);
int scheduler_wake_one(thread_queue_t *wait_queue);
void scheduler_wake_all(thread_queue_t *wait_queue);
void scheduler_finish_current(void);
void scheduler_disable_preemption(void);
void scheduler_enable_preemption(void);
void scheduler_note_running_time(uthread_t *thread, uint64_t now);
int scheduler_set_quantum_ms(int quantum_ms);
int scheduler_set_preemptive_enabled(int enabled);
int scheduler_get_context_switches(void);
double scheduler_get_scheduler_time_ms(void);
double scheduler_get_elapsed_ms(void);
int scheduler_preempt_requested(void);
void scheduler_clear_preempt_request(void);

int uthread_set_state(uthread_t *thread, thread_state_t state);
void uthread_sync_record(uthread_t *thread);
void uthread_log_context_switch(int from_id, int to_id);
void uthread_log_mutex_contention(int mutex_id, int thread_id);

#endif
