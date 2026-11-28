#pragma once

// ============================================================
// Wait queues
//
// A wait queue holds indices of TASK_BLOCKED tasks. Objects such as pipes,
// message queues, futexes and the signal layer embed one. Waking a task only
// marks it TASK_READY; the scheduler picks it up on the next switch.
// ============================================================

#define WAIT_QUEUE_MAX 16

struct WaitQueue
{
    unsigned int count;
    int tasks[WAIT_QUEUE_MAX];
};

void wait_queue_init(WaitQueue* queue);
bool wait_queue_contains(WaitQueue* queue, int task);
bool wait_queue_add(WaitQueue* queue, int task);
bool wait_queue_remove(WaitQueue* queue, int task);
int wait_queue_wake_one(WaitQueue* queue);
int wait_queue_wake_n(WaitQueue* queue, unsigned int count);
int wait_queue_wake_all(WaitQueue* queue);
