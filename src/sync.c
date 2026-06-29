#include <limits.h>
#include "sync.h"

static int next_mutex_id = 1;

int mutex_init(mutex_t *mutex) {
    if (mutex == NULL) {
        return -1;
    }
    scheduler_disable_preemption();
    mutex->id = next_mutex_id++;
    if (next_mutex_id == INT_MAX) {
        next_mutex_id = 1;
    }
    mutex->initialized = 1;
    mutex->locked = 0;
    mutex->owner = -1;
    mutex->contention_count = 0;
    scheduler_queue_init(&mutex->waiters);
    scheduler_enable_preemption();
    return 0;
}

int mutex_lock(mutex_t *mutex) {
    thread_t self;
    int result;
    if (mutex == NULL || !mutex->initialized) {
        return -1;
    }
    scheduler_disable_preemption();
    self = thread_self();
    if (!mutex->locked) {
        mutex->locked = 1;
        mutex->owner = self;
        scheduler_enable_preemption();
        return 0;
    }
    if (mutex->owner == self) {
        scheduler_enable_preemption();
        return -1;
    }
    mutex->contention_count++;
    uthread_log_mutex_contention(mutex->id, self);
    result = scheduler_block_current(&mutex->waiters);
    scheduler_enable_preemption();
    return result;
}

int mutex_unlock(mutex_t *mutex) {
    uthread_t *next_owner;
    thread_t self;
    if (mutex == NULL || !mutex->initialized) {
        return -1;
    }
    scheduler_disable_preemption();
    self = thread_self();
    if (!mutex->locked || mutex->owner != self) {
        scheduler_enable_preemption();
        return -1;
    }
    next_owner = scheduler_queue_pop(&mutex->waiters);
    if (next_owner == NULL) {
        mutex->locked = 0;
        mutex->owner = -1;
    } else {
        mutex->locked = 1;
        mutex->owner = next_owner->id;
        (void)scheduler_unblock_thread(next_owner);
    }
    scheduler_enable_preemption();
    return 0;
}

unsigned long long mutex_contentions(const mutex_t *mutex) {
    if (mutex == NULL || !mutex->initialized) {
        return 0;
    }
    return mutex->contention_count;
}

int sem_init(semaphore_t *sem, int value) {
    if (sem == NULL || value < 0) {
        return -1;
    }
    scheduler_disable_preemption();
    sem->initialized = 1;
    sem->value = value;
    sem->wait_count = 0;
    scheduler_queue_init(&sem->waiters);
    scheduler_enable_preemption();
    return 0;
}

int sem_wait(semaphore_t *sem) {
    int result;
    if (sem == NULL || !sem->initialized) {
        return -1;
    }
    scheduler_disable_preemption();
    if (sem->value > 0) {
        sem->value--;
        scheduler_enable_preemption();
        return 0;
    }
    sem->wait_count++;
    result = scheduler_block_current(&sem->waiters);
    scheduler_enable_preemption();
    return result;
}

int sem_post(semaphore_t *sem) {
    uthread_t *thread;
    if (sem == NULL || !sem->initialized) {
        return -1;
    }
    scheduler_disable_preemption();
    thread = scheduler_queue_pop(&sem->waiters);
    if (thread == NULL) {
        sem->value++;
    } else {
        (void)scheduler_unblock_thread(thread);
    }
    scheduler_enable_preemption();
    return 0;
}

unsigned long long sem_wait_count(const semaphore_t *sem) {
    if (sem == NULL || !sem->initialized) {
        return 0;
    }
    return sem->wait_count;
}
