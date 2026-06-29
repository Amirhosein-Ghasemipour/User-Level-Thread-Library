#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include "scheduler.h"

typedef struct {
    int valid;
    thread_t id;
    thread_state_t state;
    uint64_t created_ns;
    uint64_t first_run_ns;
    uint64_t finished_ns;
    uint64_t ready_since_ns;
    uint64_t last_scheduled_ns;
    uint64_t cpu_ns;
    uint64_t wait_ns;
    int has_started;
    unsigned long long context_switches;
    unsigned long long yields;
    unsigned long long preemptions;
} thread_record_t;

static uthread_t **thread_table = NULL;
static thread_record_t *thread_records = NULL;
static size_t thread_capacity = 0;
static thread_t next_thread_id = 0;
static int library_initialized = 0;
static int logging_enabled = 0;

static int ensure_capacity(thread_t id) {
    size_t old_capacity;
    size_t new_capacity;
    uthread_t **new_table;
    thread_record_t *new_records;
    if (id < 0) {
        return -1;
    }
    if ((size_t)id < thread_capacity) {
        return 0;
    }
    old_capacity = thread_capacity;
    new_capacity = old_capacity == 0 ? 16u : old_capacity;
    while ((size_t)id >= new_capacity) {
        new_capacity *= 2u;
    }
    new_table = realloc(thread_table, new_capacity * sizeof(*new_table));
    if (new_table == NULL) {
        return -1;
    }
    thread_table = new_table;
    new_records = realloc(thread_records, new_capacity * sizeof(*new_records));
    if (new_records == NULL) {
        return -1;
    }
    thread_records = new_records;
    memset(thread_table + old_capacity, 0, (new_capacity - old_capacity) * sizeof(*thread_table));
    memset(thread_records + old_capacity, 0, (new_capacity - old_capacity) * sizeof(*thread_records));
    thread_capacity = new_capacity;
    return 0;
}

static uthread_t *lookup_thread(thread_t id) {
    if (id < 0 || (size_t)id >= thread_capacity) {
        return NULL;
    }
    return thread_table[id];
}

static int valid_transition(thread_state_t from, thread_state_t to) {
    if (from == to) {
        return 1;
    }
    if (from == THREAD_NEW) {
        return to == THREAD_READY || to == THREAD_RUNNING || to == THREAD_TERMINATED;
    }
    if (from == THREAD_READY) {
        return to == THREAD_RUNNING || to == THREAD_TERMINATED;
    }
    if (from == THREAD_RUNNING) {
        return to == THREAD_READY || to == THREAD_BLOCKED || to == THREAD_TERMINATED;
    }
    if (from == THREAD_BLOCKED) {
        return to == THREAD_READY || to == THREAD_TERMINATED;
    }
    return 0;
}

const char *thread_state_name(thread_state_t state) {
    switch (state) {
        case THREAD_NEW:
            return "NEW";
        case THREAD_READY:
            return "READY";
        case THREAD_RUNNING:
            return "RUNNING";
        case THREAD_BLOCKED:
            return "BLOCKED";
        case THREAD_TERMINATED:
            return "TERMINATED";
        default:
            return "UNKNOWN";
    }
}

static void emit_state_event(thread_t id, thread_state_t state) {
    if (logging_enabled) {
        printf("[%.3f ms] T%d -> %s\n", thread_elapsed_ms(), id, thread_state_name(state));
    }
}

void uthread_log_context_switch(int from_id, int to_id) {
    if (logging_enabled) {
        printf("[%.3f ms] context switch: T%d -> T%d\n", thread_elapsed_ms(), from_id, to_id);
    }
}

void uthread_log_mutex_contention(int mutex_id, int thread_id) {
    if (logging_enabled) {
        printf("[%.3f ms] mutex M%d contended by T%d\n", thread_elapsed_ms(), mutex_id, thread_id);
    }
}

void uthread_sync_record(uthread_t *thread) {
    thread_record_t *record;
    if (thread == NULL || thread->id < 0) {
        return;
    }
    if (ensure_capacity(thread->id) != 0) {
        return;
    }
    record = &thread_records[thread->id];
    record->valid = 1;
    record->id = thread->id;
    record->state = thread->state;
    record->created_ns = thread->created_ns;
    record->first_run_ns = thread->first_run_ns;
    record->finished_ns = thread->finished_ns;
    record->ready_since_ns = thread->ready_since_ns;
    record->last_scheduled_ns = thread->last_scheduled_ns;
    record->cpu_ns = thread->cpu_ns;
    record->wait_ns = thread->wait_ns;
    record->has_started = thread->has_started;
    record->context_switches = thread->context_switches;
    record->yields = thread->yields;
    record->preemptions = thread->preemptions;
}

int uthread_set_state(uthread_t *thread, thread_state_t state) {
    if (thread == NULL) {
        return -1;
    }
    if (!valid_transition(thread->state, state)) {
        return -1;
    }
    if (thread->state != state) {
        thread->state = state;
        uthread_sync_record(thread);
        emit_state_event(thread->id, state);
    }
    return 0;
}

static void fill_stats_from_record(const thread_record_t *record, thread_stats_t *stats, uint64_t now) {
    uint64_t cpu_ns = record->cpu_ns;
    uint64_t wait_ns = record->wait_ns;
    uint64_t finished_ns = record->finished_ns;
    uint64_t response_ns = 0;
    if (record->state == THREAD_RUNNING && record->last_scheduled_ns != 0 && now >= record->last_scheduled_ns) {
        cpu_ns += now - record->last_scheduled_ns;
    }
    if (record->state == THREAD_READY && record->ready_since_ns != 0 && now >= record->ready_since_ns) {
        wait_ns += now - record->ready_since_ns;
    }
    if (finished_ns == 0) {
        finished_ns = now;
    }
    if (record->has_started && record->first_run_ns >= record->created_ns) {
        response_ns = record->first_run_ns - record->created_ns;
    }
    stats->id = record->id;
    stats->state = record->state;
    stats->context_switches = record->context_switches;
    stats->yields = record->yields;
    stats->preemptions = record->preemptions;
    stats->cpu_time_ms = scheduler_ns_to_ms(cpu_ns);
    stats->wait_time_ms = scheduler_ns_to_ms(wait_ns);
    stats->turnaround_time_ms = finished_ns >= record->created_ns ? scheduler_ns_to_ms(finished_ns - record->created_ns) : 0.0;
    stats->response_time_ms = scheduler_ns_to_ms(response_ns);
}

static void destroy_thread(uthread_t *thread) {
    if (thread == NULL) {
        return;
    }
    uthread_sync_record(thread);
    if (thread->id >= 0 && (size_t)thread->id < thread_capacity && thread_table[thread->id] == thread) {
        thread_table[thread->id] = NULL;
    }
    scheduler_queue_clear(&thread->joiners);
    free(thread->stack);
    free(thread);
}

static void thread_bootstrap(void) {
    uthread_t *thread = scheduler_current_thread;
    scheduler_enable_preemption();
    if (thread != NULL && thread->entry != NULL) {
        thread->entry(thread->arg);
    }
    thread_exit();
}

int thread_libinit(int quantum_ms, int preemptive) {
    uthread_t *main_thread;
    if (library_initialized) {
        (void)thread_set_quantum(quantum_ms > 0 ? quantum_ms : 10);
        (void)thread_set_preemptive(preemptive);
        return 0;
    }
    if (scheduler_init(quantum_ms, preemptive) != 0) {
        return -1;
    }
    next_thread_id = 0;
    if (ensure_capacity(0) != 0) {
        scheduler_shutdown();
        return -1;
    }
    main_thread = calloc(1, sizeof(*main_thread));
    if (main_thread == NULL) {
        scheduler_shutdown();
        return -1;
    }
    main_thread->id = next_thread_id++;
    main_thread->state = THREAD_RUNNING;
    main_thread->is_main = 1;
    main_thread->created_ns = scheduler_now_ns();
    main_thread->first_run_ns = main_thread->created_ns;
    main_thread->has_started = 1;
    main_thread->last_scheduled_ns = main_thread->created_ns;
    scheduler_queue_init(&main_thread->joiners);
    if (getcontext(&main_thread->context) != 0) {
        free(main_thread);
        scheduler_shutdown();
        return -1;
    }
    thread_table[main_thread->id] = main_thread;
    scheduler_set_current(main_thread);
    uthread_sync_record(main_thread);
    library_initialized = 1;
    scheduler_start_timer();
    return 0;
}

void thread_libshutdown(void) {
    size_t i;
    if (!library_initialized) {
        return;
    }
    scheduler_disable_preemption();
    for (i = 0; i < thread_capacity; i++) {
        if (thread_table[i] != NULL) {
            destroy_thread(thread_table[i]);
        }
    }
    free(thread_table);
    free(thread_records);
    thread_table = NULL;
    thread_records = NULL;
    thread_capacity = 0;
    next_thread_id = 0;
    library_initialized = 0;
    logging_enabled = 0;
    scheduler_shutdown();
}

int thread_create(thread_t *tid, void (*func)(void *), void *arg) {
    uthread_t *thread;
    thread_t id;
    if (func == NULL) {
        return -1;
    }
    if (!library_initialized && thread_libinit(10, 1) != 0) {
        return -1;
    }
    scheduler_disable_preemption();
    id = next_thread_id++;
    if (ensure_capacity(id) != 0) {
        scheduler_enable_preemption();
        return -1;
    }
    thread = calloc(1, sizeof(*thread));
    if (thread == NULL) {
        scheduler_enable_preemption();
        return -1;
    }
    thread->id = id;
    thread->state = THREAD_NEW;
    thread->entry = func;
    thread->arg = arg;
    thread->stack_size = UTHREAD_STACK_SIZE;
    thread->created_ns = scheduler_now_ns();
    scheduler_queue_init(&thread->joiners);
    thread->stack = malloc(thread->stack_size);
    if (thread->stack == NULL) {
        free(thread);
        scheduler_enable_preemption();
        return -1;
    }
    if (getcontext(&thread->context) != 0) {
        free(thread->stack);
        free(thread);
        scheduler_enable_preemption();
        return -1;
    }
    thread->context.uc_stack.ss_sp = thread->stack;
    thread->context.uc_stack.ss_size = thread->stack_size;
    thread->context.uc_stack.ss_flags = 0;
    thread->context.uc_link = NULL;
    makecontext(&thread->context, thread_bootstrap, 0);
    thread_table[id] = thread;
    uthread_sync_record(thread);
    emit_state_event(id, THREAD_NEW);
    if (scheduler_enqueue_ready(thread) != 0) {
        thread_table[id] = NULL;
        destroy_thread(thread);
        scheduler_enable_preemption();
        return -1;
    }
    if (tid != NULL) {
        *tid = id;
    }
    scheduler_enable_preemption();
    return 0;
}

void thread_exit(void) {
    uthread_t *thread;
    uint64_t now;
    if (!library_initialized) {
        exit(0);
    }
    scheduler_disable_preemption();
    thread = scheduler_current_thread;
    if (thread == NULL) {
        scheduler_enable_preemption();
        exit(0);
    }
    now = scheduler_now_ns();
    scheduler_note_running_time(thread, now);
    thread->finished_ns = now;
    (void)uthread_set_state(thread, THREAD_TERMINATED);
    scheduler_wake_all(&thread->joiners);
    if (thread->is_main) {
        scheduler_enable_preemption();
        thread_libshutdown();
        exit(0);
    }
    scheduler_finish_current();
    abort();
}

int thread_yield(void) {
    if (!library_initialized) {
        return -1;
    }
    return scheduler_yield_current(0);
}

int thread_join(thread_t tid) {
    uthread_t *target;
    uthread_t *self;
    int result = 0;
    if (!library_initialized) {
        return -1;
    }
    scheduler_disable_preemption();
    self = scheduler_current_thread;
    target = lookup_thread(tid);
    if (target == NULL || self == NULL || target == self || target->is_main || target->joined) {
        scheduler_enable_preemption();
        return -1;
    }
    target->joined = 1;
    if (target->state != THREAD_TERMINATED) {
        result = scheduler_block_current(&target->joiners);
    }
    if (result == 0) {
        destroy_thread(target);
    } else {
        target->joined = 0;
    }
    scheduler_enable_preemption();
    return result;
}

thread_t thread_self(void) {
    if (scheduler_current_thread == NULL) {
        return -1;
    }
    return scheduler_current_thread->id;
}

int thread_set_quantum(int quantum_ms) {
    if (!library_initialized) {
        return -1;
    }
    return scheduler_set_quantum_ms(quantum_ms);
}

int thread_set_preemptive(int enabled) {
    if (!library_initialized) {
        return -1;
    }
    return scheduler_set_preemptive_enabled(enabled);
}

void thread_poll(void) {
    if (!library_initialized) {
        return;
    }
    if (scheduler_preempt_requested() && scheduler_has_ready()) {
        scheduler_clear_preempt_request();
        (void)scheduler_yield_current(1);
    }
}

int thread_get_stats(thread_t tid, thread_stats_t *stats) {
    uint64_t now;
    if (stats == NULL || tid < 0 || (size_t)tid >= thread_capacity) {
        return -1;
    }
    scheduler_disable_preemption();
    now = scheduler_now_ns();
    if (thread_table[tid] != NULL) {
        uthread_sync_record(thread_table[tid]);
    }
    if (!thread_records[tid].valid) {
        scheduler_enable_preemption();
        return -1;
    }
    fill_stats_from_record(&thread_records[tid], stats, now);
    scheduler_enable_preemption();
    return 0;
}

int thread_total_context_switches(void) {
    return scheduler_get_context_switches();
}

double thread_scheduler_time_ms(void) {
    return scheduler_get_scheduler_time_ms();
}

double thread_elapsed_ms(void) {
    return scheduler_get_elapsed_ms();
}

void thread_log_enabled(int enabled) {
    logging_enabled = enabled != 0;
}

int thread_active_count(void) {
    size_t i;
    int count = 0;
    if (!library_initialized) {
        return 0;
    }
    scheduler_disable_preemption();
    for (i = 0; i < thread_capacity; i++) {
        if (thread_table[i] != NULL && !thread_table[i]->is_main && thread_table[i]->state != THREAD_TERMINATED) {
            count++;
        }
    }
    scheduler_enable_preemption();
    return count;
}
