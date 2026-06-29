# User-Level Threading Library

This project implements a user-space threading library in C using `ucontext`, `signal`, and `setitimer`. It includes a FIFO round-robin scheduler, deferred timer preemption, thread lifecycle management, joins, blocking mutexes, counting semaphores, event logging, and automated benchmark tests.

## Requirements

- Linux or WSL (A terminal with ANSI color support is recommended for optimal test output viewing)
- `gcc`
- `make`
- Standard C library headers, including `ucontext.h`, `signal.h`, and `sys/time.h`

No pthreads, POSIX semaphores, OpenMP, or external threading runtimes are used.

## Build

From the project root:

```sh
make
```

This builds:

- `libuthread.a`
- `build/test_coop_vs_preempt`
- `build/test_quantum_impact`
- `build/test_mutex_contention`
- `build/test_workload`

The Makefile uses:

```sh
gcc -std=c11 -Wall -Wextra -O2 -g -D_GNU_SOURCE -Iinclude
```

## Run All Tests

```sh
make test
```

Each test prints formatted benchmark data in ASCII tables and ends with either a colorized `[RESULT] TESTS PASSED SUCCESSFULLY` or `[RESULT] TESTS FAILED`.

## Run Individual Benchmarks

Build first:

```sh
make
```

Then run any benchmark directly:

```sh
./build/test_coop_vs_preempt
./build/test_quantum_impact
./build/test_mutex_contention
./build/test_workload
```

## Benchmark Descriptions

### Cooperative vs Preemptive Scheduling

```sh
./build/test_coop_vs_preempt
```

Compares cooperative scheduling against timer-driven deferred preemption, displaying the results in a clean comparison table.

Table Metrics:
- **Mode:** Cooperative or Preemptive
- **Avg Resp (ms):** Average time from thread creation to first execution
- **Fairness Var:** Variance of CPU time across worker threads
- **Sched (ms):** Measured scheduler overhead
- **Context Swchs:** Total scheduler context switches
- **Preempts:** Number of timer-triggered preemptions

### Quantum Impact

```sh
./build/test_quantum_impact
```

Runs the same workload with quantum values of 5 ms, 10 ms, and 50 ms to demonstrate the trade-off between responsiveness and overhead.

Table Metrics:
- **Quantum (ms):** Configured scheduler quantum (5, 10, or 50)
- **Throughput (Threads/sec):** Completed threads per second
- **Latency (ms):** Total time to finish the fixed workload
- **Context Swchs:** Total context switches required

### Mutex Contention Stress Test

```sh
./build/test_mutex_contention
```

Creates 20 threads that increment one shared counter 10,000 times each under a blocking mutex to verify race-condition prevention.

Expected output metrics:
- **Expected Final Counter** must display `200000`
- **Actual Final Counter** must match the expected total exactly
- **Total Mutex Contentions** highlights the number of times threads were safely blocked and woken up.

### CPU-Bound vs I/O-Bound Workload

```sh
./build/test_workload
```

Compares CPU-bound worker threads with I/O-like worker threads that frequently yield, demonstrating the scheduler's ability to balance diverse processing demands.

Table Metrics:
- **Workload Type:** CPU-Bound vs I/O-Bound
- **Total CPU Time (ms):** Aggregate CPU time for the workload group
- **Average CPU Time (ms):** Average CPU time per thread in the group
- The test also prints the **Total Context Switches** executed during the workload lifecycle.

## Clean Build Artifacts

```sh
make clean
```

This removes `build/` and `libuthread.a`.

## Basic Library Usage

Include the headers:

```c
#include "uthread.h"
#include "sync.h"
```

Initialize the runtime:

```c
thread_libinit(10, 1);
```

The first argument is the quantum in milliseconds. The second argument enables preemptive mode when nonzero.

Create and join threads:

```c
thread_t tid;
thread_create(&tid, worker_function, worker_arg);
thread_join(tid);
```

Yield cooperatively:

```c
thread_yield();
```

Poll for deferred timer preemption inside long CPU loops:

```c
thread_poll();
```

Shut down the runtime:

```c
thread_libshutdown();
```

## Synchronization Usage

Mutex:

```c
mutex_t mutex;
mutex_init(&mutex);
mutex_lock(&mutex);
mutex_unlock(&mutex);
```

Semaphore:

```c
semaphore_t sem;
sem_init(&sem, 1);
sem_wait(&sem);
sem_post(&sem);
```

Both mutexes and semaphores block waiting threads and wake them in FIFO order.

## Event Logging

Event logging is disabled by default. Enable it with:

```c
thread_log_enabled(1);
```

Logged events include state transitions, context switches, and mutex contention.

Example format:

```text
[12.441 ms] T3 -> READY
[12.445 ms] context switch: T3 -> T5
[12.452 ms] mutex M1 contended by T5
```