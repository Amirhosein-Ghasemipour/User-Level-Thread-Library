#ifndef SYNC_H
#define SYNC_H

#include "scheduler.h"

typedef struct {
    int id;
    int initialized;
    int locked;
    thread_t owner;
    unsigned long long contention_count;
    thread_queue_t waiters;
} mutex_t;

typedef struct {
    int initialized;
    int value;
    unsigned long long wait_count;
    thread_queue_t waiters;
} semaphore_t;

int mutex_init(mutex_t *mutex);
int mutex_lock(mutex_t *mutex);
int mutex_unlock(mutex_t *mutex);
unsigned long long mutex_contentions(const mutex_t *mutex);
int sem_init(semaphore_t *sem, int value);
int sem_wait(semaphore_t *sem);
int sem_post(semaphore_t *sem);
unsigned long long sem_wait_count(const semaphore_t *sem);

#endif
