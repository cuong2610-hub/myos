#include "ipc/futex.h"
#include "kernel/signal.h"

// ============================================================
// Futexes
// ============================================================

struct FutexEntry
{
    bool in_use;
    SignalState* process;
    unsigned int address;
    WaitQueue wait;
};

static FutexEntry futexes[MAX_FUTEXES];

void futex_init()
{
    for (int i = 0; i < MAX_FUTEXES; i++)
    {
        futexes[i].in_use = false;
        futexes[i].process = 0;
        futexes[i].address = 0;
        wait_queue_init(&futexes[i].wait);
    }
}

WaitQueue* futex_lookup(SignalState* process, unsigned int address, bool create)
{
    if (process == 0)
    {
        return 0;
    }

    for (int i = 0; i < MAX_FUTEXES; i++)
    {
        if (futexes[i].in_use &&
            futexes[i].process == process &&
            futexes[i].address == address)
        {
            return &futexes[i].wait;
        }
    }

    if (!create)
    {
        return 0;
    }

    for (int i = 0; i < MAX_FUTEXES; i++)
    {
        if (!futexes[i].in_use)
        {
            futexes[i].in_use = true;
            futexes[i].process = process;
            futexes[i].address = address;
            wait_queue_init(&futexes[i].wait);
            return &futexes[i].wait;
        }
    }
    return 0;
}

void futex_release_if_empty(SignalState* process, unsigned int address)
{
    for (int i = 0; i < MAX_FUTEXES; i++)
    {
        if (futexes[i].in_use &&
            futexes[i].process == process &&
            futexes[i].address == address &&
            futexes[i].wait.count == 0)
        {
            futexes[i].in_use = false;
            futexes[i].process = 0;
            futexes[i].address = 0;
        }
    }
}

void futex_cleanup(SignalState* process)
{
    if (process == 0)
    {
        return;
    }
    for (int i = 0; i < MAX_FUTEXES; i++)
    {
        if (futexes[i].in_use && futexes[i].process == process)
        {
            wait_queue_wake_all(&futexes[i].wait);
            futexes[i].in_use = false;
            futexes[i].process = 0;
            futexes[i].address = 0;
        }
    }
}

void futex_remove_waiter(int task)
{
    for (int i = 0; i < MAX_FUTEXES; i++)
    {
        if (futexes[i].in_use)
        {
            wait_queue_remove(&futexes[i].wait, task);
        }
    }
}

unsigned int futex_count()
{
    unsigned int count = 0;
    for (int i = 0; i < MAX_FUTEXES; i++)
    {
        if (futexes[i].in_use)
        {
            count++;
        }
    }
    return count;
}
