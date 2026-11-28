#pragma once

#include "sched/wait.h"

struct SignalState;

// ============================================================
// Futexes
//
// A futex is a wait queue keyed by (process, user address). It gives userland
// the primitives needed to build mutexes, semaphores and condition variables
// without a kernel-side object handle. Kernel tasks use the same mechanism
// with their private SignalState as the process key.
// ============================================================

#define MAX_FUTEXES 64

void futex_init();
WaitQueue* futex_lookup(SignalState* process, unsigned int address, bool create);
void futex_release_if_empty(SignalState* process, unsigned int address);
void futex_cleanup(SignalState* process);
void futex_remove_waiter(int task);
unsigned int futex_count();
