#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include "scheduler.h"

uthread_t *scheduler_current_thread = NULL;

static thread_queue_t ready_queue;
static thread_queue_t blocked_queue;
static sigset_t timer_signal_set;
static struct sigaction previous_action;
static int previous_action_valid = 0;
static int scheduler_ready = 0;
static int scheduler_preemptive_enabled = 0;
static int scheduler_quantum_ms_value = 10;
static uint64_t scheduler_started_ns = 0;
static uint64_t scheduler_logic_ns = 0;
static int scheduler_context_switches = 0;
static volatile sig_atomic_t preemption_depth = 0;
static volatile sig_atomic_t preempt_requested_flag = 0;

uint64_t scheduler_now_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return ((uint64_t)ts.tv_sec * 1000000000ull) + (uint64_t)ts.tv_nsec;
}

double scheduler_ns_to_ms(uint64_t ns) {
    return (double)ns / 1000000.0;
}

void scheduler_queue_init(thread_queue_t *queue) {
    if (queue == NULL) {
        return;
    }
    queue->head = NULL;
    queue->tail = NULL;
    queue->length = 0;
}

int scheduler_queue_push(thread_queue_t *queue, uthread_t *thread) {
    thread_queue_node_t *node;
    if (queue == NULL || thread == NULL) {
        return -1;
    }
    node = malloc(sizeof(*node));
    if (node == NULL) {
        return -1;
    }
    node->thread = thread;
    node->next = NULL;
    if (queue->tail == NULL) {
        queue->head = node;
        queue->tail = node;
    } else {
        queue->tail->next = node;
        queue->tail = node;
    }
    queue->length++;
    return 0;
}

uthread_t *scheduler_queue_pop(thread_queue_t *queue) {
    thread_queue_node_t *node;
    uthread_t *thread;
    if (queue == NULL || queue->head == NULL) {
        return NULL;
    }
    node = queue->head;
    thread = node->thread;
    queue->head = node->next;
    if (queue->head == NULL) {
        queue->tail = NULL;
    }
    queue->length--;
    free(node);
    return thread;
}

int scheduler_queue_empty(const thread_queue_t *queue) {
    return queue == NULL || queue->head == NULL;
}

void scheduler_queue_remove(thread_queue_t *queue, uthread_t *thread) {
    thread_queue_node_t *prev = NULL;
    thread_queue_node_t *cur;
    if (queue == NULL || thread == NULL) {
        return;
    }
    cur = queue->head;
    while (cur != NULL) {
        if (cur->thread == thread) {
            if (prev == NULL) {
                queue->head = cur->next;
            } else {
                prev->next = cur->next;
            }
            if (queue->tail == cur) {
                queue->tail = prev;
            }
            queue->length--;
            free(cur);
            return;
        }
        prev = cur;
        cur = cur->next;
    }
}

void scheduler_queue_clear(thread_queue_t *queue) {
    while (!scheduler_queue_empty(queue)) {
        (void)scheduler_queue_pop(queue);
    }
}

static void scheduler_add_logic_time(uint64_t start_ns) {
    uint64_t end_ns = scheduler_now_ns();
    if (end_ns >= start_ns) {
        scheduler_logic_ns += end_ns - start_ns;
    }
}

void scheduler_note_running_time(uthread_t *thread, uint64_t now) {
    if (thread == NULL || thread->state != THREAD_RUNNING || thread->last_scheduled_ns == 0) {
        return;
    }
    if (now >= thread->last_scheduled_ns) {
        thread->cpu_ns += now - thread->last_scheduled_ns;
    }
    thread->last_scheduled_ns = 0;
    uthread_sync_record(thread);
}

int scheduler_enqueue_ready(uthread_t *thread) {
    uint64_t now;
    if (thread == NULL) {
        return -1;
    }
    now = scheduler_now_ns();
    thread->ready_since_ns = now;
    if (uthread_set_state(thread, THREAD_READY) != 0) {
        return -1;
    }
    if (scheduler_queue_push(&ready_queue, thread) != 0) {
        return -1;
    }
    return 0;
}

uthread_t *scheduler_dequeue_ready(void) {
    return scheduler_queue_pop(&ready_queue);
}

int scheduler_has_ready(void) {
    return !scheduler_queue_empty(&ready_queue);
}

static void scheduler_arm_timer(void) {
    struct itimerval timer;
    memset(&timer, 0, sizeof(timer));
    if (scheduler_ready && scheduler_preemptive_enabled && scheduler_quantum_ms_value > 0) {
        timer.it_interval.tv_sec = scheduler_quantum_ms_value / 1000;
        timer.it_interval.tv_usec = (scheduler_quantum_ms_value % 1000) * 1000;
        timer.it_value = timer.it_interval;
        if (timer.it_value.tv_sec == 0 && timer.it_value.tv_usec == 0) {
            timer.it_value.tv_usec = 1000;
            timer.it_interval.tv_usec = 1000;
        }
    }
    (void)setitimer(ITIMER_REAL, &timer, NULL);
}

static void timer_handler(int signo, siginfo_t *info, void *context) {
    (void)signo;
    (void)info;
    (void)context;
    preempt_requested_flag = 1;
}

int scheduler_init(int quantum_ms, int preemptive) {
    struct sigaction action;
    if (quantum_ms <= 0) {
        quantum_ms = 10;
    }
    scheduler_queue_init(&ready_queue);
    scheduler_queue_init(&blocked_queue);
    scheduler_current_thread = NULL;
    scheduler_quantum_ms_value = quantum_ms;
    scheduler_preemptive_enabled = preemptive != 0;
    scheduler_started_ns = scheduler_now_ns();
    scheduler_logic_ns = 0;
    scheduler_context_switches = 0;
    preemption_depth = 0;
    preempt_requested_flag = 0;
    sigemptyset(&timer_signal_set);
    sigaddset(&timer_signal_set, SIGALRM);
    memset(&action, 0, sizeof(action));
    action.sa_sigaction = timer_handler;
    sigemptyset(&action.sa_mask);
    sigaddset(&action.sa_mask, SIGALRM);
    action.sa_flags = SA_SIGINFO;
    if (sigaction(SIGALRM, &action, &previous_action) != 0) {
        return -1;
    }
    previous_action_valid = 1;
    scheduler_ready = 1;
    return 0;
}

void scheduler_start_timer(void) {
    scheduler_arm_timer();
}

void scheduler_shutdown(void) {
    struct itimerval timer;
    memset(&timer, 0, sizeof(timer));
    (void)setitimer(ITIMER_REAL, &timer, NULL);
    scheduler_queue_clear(&ready_queue);
    scheduler_queue_clear(&blocked_queue);
    if (previous_action_valid) {
        (void)sigaction(SIGALRM, &previous_action, NULL);
        previous_action_valid = 0;
    }
    scheduler_current_thread = NULL;
    scheduler_ready = 0;
    scheduler_preemptive_enabled = 0;
    preempt_requested_flag = 0;
    preemption_depth = 0;
    sigprocmask(SIG_UNBLOCK, &timer_signal_set, NULL);
}

void scheduler_set_current(uthread_t *thread) {
    scheduler_current_thread = thread;
}

void scheduler_disable_preemption(void) {
    if (!scheduler_ready) {
        return;
    }
    sigprocmask(SIG_BLOCK, &timer_signal_set, NULL);
    preemption_depth++;
}

void scheduler_enable_preemption(void) {
    if (!scheduler_ready) {
        return;
    }
    if (preemption_depth <= 0) {
        preemption_depth = 0;
        sigprocmask(SIG_UNBLOCK, &timer_signal_set, NULL);
        return;
    }
    preemption_depth--;
    if (preemption_depth == 0) {
        sigprocmask(SIG_UNBLOCK, &timer_signal_set, NULL);
    }
}

static void scheduler_prepare_next(uthread_t *next, uint64_t now) {
    if (next->state == THREAD_READY) {
        if (next->ready_since_ns != 0 && now >= next->ready_since_ns) {
            next->wait_ns += now - next->ready_since_ns;
        }
        next->ready_since_ns = 0;
        (void)uthread_set_state(next, THREAD_RUNNING);
    }
    if (!next->has_started) {
        next->has_started = 1;
        next->first_run_ns = now;
    }
    next->last_scheduled_ns = now;
    next->context_switches++;
    scheduler_context_switches++;
    uthread_sync_record(next);
}

static void scheduler_switch_to(uthread_t *prev, uthread_t *next, int save_current) {
    uint64_t start_ns = scheduler_now_ns();
    int prev_id = prev == NULL ? -1 : prev->id;
    if (next == NULL) {
        scheduler_add_logic_time(start_ns);
        return;
    }
    scheduler_current_thread = next;
    scheduler_prepare_next(next, start_ns);
    uthread_log_context_switch(prev_id, next->id);
    scheduler_add_logic_time(start_ns);
    preemption_depth = 0;
    if (save_current) {
        if (swapcontext(&prev->context, &next->context) != 0) {
            perror("swapcontext");
            abort();
        }
    } else {
        if (setcontext(&next->context) != 0) {
            perror("setcontext");
            abort();
        }
    }
}

int scheduler_yield_current(int from_preemption) {
    uthread_t *prev;
    uthread_t *next;
    uint64_t now;
    scheduler_disable_preemption();
    preempt_requested_flag = 0;
    prev = scheduler_current_thread;
    if (prev == NULL) {
        scheduler_enable_preemption();
        return -1;
    }
    if (scheduler_queue_empty(&ready_queue)) {
        scheduler_enable_preemption();
        return 0;
    }
    now = scheduler_now_ns();
    scheduler_note_running_time(prev, now);
    if (from_preemption) {
        prev->preemptions++;
    } else {
        prev->yields++;
    }
    if (scheduler_enqueue_ready(prev) != 0) {
        (void)uthread_set_state(prev, THREAD_RUNNING);
        prev->last_scheduled_ns = scheduler_now_ns();
        scheduler_enable_preemption();
        return -1;
    }
    next = scheduler_dequeue_ready();
    scheduler_switch_to(prev, next, 1);
    scheduler_enable_preemption();
    return 0;
}

int scheduler_block_current(thread_queue_t *wait_queue) {
    uthread_t *prev;
    uthread_t *next;
    uint64_t now;
    if (wait_queue == NULL) {
        return -1;
    }
    prev = scheduler_current_thread;
    if (prev == NULL) {
        return -1;
    }
    if (scheduler_queue_push(wait_queue, prev) != 0) {
        return -1;
    }
    if (scheduler_queue_push(&blocked_queue, prev) != 0) {
        scheduler_queue_remove(wait_queue, prev);
        return -1;
    }
    next = scheduler_dequeue_ready();
    if (next == NULL) {
        scheduler_queue_remove(wait_queue, prev);
        scheduler_queue_remove(&blocked_queue, prev);
        return -1;
    }
    now = scheduler_now_ns();
    scheduler_note_running_time(prev, now);
    (void)uthread_set_state(prev, THREAD_BLOCKED);
    scheduler_switch_to(prev, next, 1);
    return 0;
}

int scheduler_unblock_thread(uthread_t *thread) {
    if (thread == NULL) {
        return 0;
    }
    scheduler_queue_remove(&blocked_queue, thread);
    return scheduler_enqueue_ready(thread);
}

int scheduler_wake_one(thread_queue_t *wait_queue) {
    uthread_t *thread;
    if (wait_queue == NULL) {
        return 0;
    }
    thread = scheduler_queue_pop(wait_queue);
    if (thread == NULL) {
        return 0;
    }
    (void)scheduler_unblock_thread(thread);
    return 1;
}

void scheduler_wake_all(thread_queue_t *wait_queue) {
    while (scheduler_wake_one(wait_queue)) {
    }
}

void scheduler_finish_current(void) {
    uthread_t *prev = scheduler_current_thread;
    uthread_t *next = scheduler_dequeue_ready();
    if (next == NULL) {
        exit(0);
    }
    scheduler_switch_to(prev, next, 0);
}

int scheduler_set_quantum_ms(int quantum_ms) {
    if (quantum_ms <= 0) {
        return -1;
    }
    scheduler_disable_preemption();
    scheduler_quantum_ms_value = quantum_ms;
    scheduler_arm_timer();
    scheduler_enable_preemption();
    return 0;
}

int scheduler_set_preemptive_enabled(int enabled) {
    scheduler_disable_preemption();
    scheduler_preemptive_enabled = enabled != 0;
    scheduler_arm_timer();
    scheduler_enable_preemption();
    return 0;
}

int scheduler_get_context_switches(void) {
    return scheduler_context_switches;
}

double scheduler_get_scheduler_time_ms(void) {
    return scheduler_ns_to_ms(scheduler_logic_ns);
}

double scheduler_get_elapsed_ms(void) {
    uint64_t now = scheduler_now_ns();
    if (scheduler_started_ns == 0 || now < scheduler_started_ns) {
        return 0.0;
    }
    return scheduler_ns_to_ms(now - scheduler_started_ns);
}

int scheduler_preempt_requested(void) {
    return preempt_requested_flag != 0;
}

void scheduler_clear_preempt_request(void) {
    preempt_requested_flag = 0;
}
