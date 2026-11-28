#include "kernel/signal.h"
#include "mm/heap.h"
#include "sched/task.h"

// ============================================================
// Signals / process notifications
// ============================================================

SignalState* signal_state_create()
{
    SignalState* state = (SignalState*)kmalloc(sizeof(SignalState));
    if (state == 0)
    {
        return 0;
    }
    state->refs = 1;
    state->pending = 0;
    state->blocked = 0;
    state->wait_set = 0;
    wait_queue_init(&state->wait);
    return state;
}

void signal_state_add_ref(SignalState* state)
{
    if (state != 0)
    {
        state->refs++;
    }
}

void signal_state_release(SignalState* state)
{
    if (state == 0)
    {
        return;
    }
    if (state->refs > 0)
    {
        state->refs--;
    }
    if (state->refs != 0)
    {
        return;
    }

    wait_queue_wake_all(&state->wait);
    state->pending = 0;
    state->blocked = 0;
    state->wait_set = 0;
    kfree(state);
}

void signal_init()
{
    // Signal state is allocated per process and released with its last task.
}

bool signal_is_fatal(unsigned int sig)
{
    switch (sig)
    {
        case SIGHUP:
        case SIGINT:
        case SIGQUIT:
        case SIGKILL:
        case SIGSEGV:
        case SIGTERM:
            return true;
        default:
            return false;
    }
}

static SignalState* find_process_signals(unsigned int pid)
{
    for (int i = 2; i < MAX_TASKS; i++)
    {
        if (tasks[i].signals != 0 &&
            tasks[i].state != TASK_UNUSED &&
            tasks[i].state != TASK_DEAD &&
            (tasks[i].tgid == pid || tasks[i].pid == pid))
        {
            return tasks[i].signals;
        }
    }
    return 0;
}

static void wake_signal_waiters(SignalState* state, unsigned int bit)
{
    if (state == 0)
    {
        return;
    }

    // Tasks blocked on the process wait queue are woken by the queue helper.
    wait_queue_wake_all(&state->wait);

    // sigwait() uses timed sleeps so it can honour a timeout. A matching
    // pending signal wakes those sleepers immediately instead of waiting for
    // the next timer tick boundary.
    for (int i = 2; i < MAX_TASKS; i++)
    {
        if (tasks[i].signals == state &&
            tasks[i].state == TASK_SLEEPING &&
            (state->wait_set & bit) != 0)
        {
            task_mark_ready(i);
        }
    }
}

SignalResult signal_send(unsigned int tgid, unsigned int sig)
{
    if (tgid <= 1 || !SIGNAL_VALID(sig))
    {
        return SIGNAL_INVALID;
    }

    SignalState* state = find_process_signals(tgid);
    if (state == 0)
    {
        return SIGNAL_INVALID;
    }

    unsigned int bit = SIGNAL_BIT(sig);
    state->pending |= bit;
    wake_signal_waiters(state, bit);

    // A fatal signal is only a notification when a thread is explicitly
    // waiting for it; otherwise it terminates the whole process.
    if (signal_is_fatal(sig) && (state->wait_set & bit) == 0)
    {
        for (int i = 2; i < MAX_TASKS; i++)
        {
            if (tasks[i].signals == state && i == current_task)
            {
                return SIGNAL_TERMINATE_SELF;
            }
        }

        task_kill_space(state, -(int)sig);
        return SIGNAL_TERMINATE_OTHER;
    }

    return SIGNAL_QUEUED;
}

unsigned int signal_pending_mask(SignalState* state)
{
    if (state == 0)
    {
        return 0;
    }
    return state->pending & ~state->blocked;
}

unsigned int signal_take_pending(SignalState* state, unsigned int set)
{
    if (state == 0)
    {
        return 0;
    }

    unsigned int mask = state->pending & set & ~state->blocked;
    if (mask == 0)
    {
        return 0;
    }

    for (unsigned int sig = 1; sig <= 31; sig++)
    {
        unsigned int bit = SIGNAL_BIT(sig);
        if (mask & bit)
        {
            state->pending &= ~bit;
            return sig;
        }
    }
    return 0;
}

void signal_notify_parent(unsigned int ppid, unsigned int sig)
{
    if (ppid <= 1)
    {
        return;
    }
    signal_send(ppid, sig);
}
