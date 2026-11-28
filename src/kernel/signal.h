#pragma once

#include "sched/wait.h"

// ============================================================
// Signals / process notifications
//
// MyOS uses a cooperative notification model: signals are queued in a
// process-wide pending mask and consumed with sigwait(). Fatal signals
// (HUP/INT/QUIT/KILL/SEGV/TERM) terminate the process unless a thread has
// registered interest in that signal with sigwait(). SIGCHLD notifies a
// parent that a child exited.
// ============================================================

#define SIGHUP    1
#define SIGINT    2
#define SIGQUIT   3
#define SIGKILL   9
#define SIGUSR1   10
#define SIGSEGV   11
#define SIGUSR2   12
#define SIGPIPE   13
#define SIGTERM   15
#define SIGCHLD   17
#define SIGCONT   18
#define SIGSTOP   19

#define SIGNAL_BIT(sig) (1U << ((sig) - 1))
#define SIGNAL_VALID(sig) ((sig) >= 1 && (sig) <= 31)

// Signal state is shared by every thread in a process. It is deliberately
// independent of AddressSpace so kernel tasks can receive notifications too.
struct SignalState
{
    unsigned int refs;
    unsigned int pending;
    unsigned int blocked;
    unsigned int wait_set;
    WaitQueue wait;
};

enum SignalResult
{
    SIGNAL_INVALID = 0,
    SIGNAL_QUEUED,
    SIGNAL_TERMINATE_SELF,
    SIGNAL_TERMINATE_OTHER
};

SignalState* signal_state_create();
void signal_state_add_ref(SignalState* state);
void signal_state_release(SignalState* state);

void signal_init();
bool signal_is_fatal(unsigned int sig);
SignalResult signal_send(unsigned int tgid, unsigned int sig);
unsigned int signal_pending_mask(SignalState* state);
unsigned int signal_take_pending(SignalState* state, unsigned int set);
void signal_notify_parent(unsigned int ppid, unsigned int sig);
