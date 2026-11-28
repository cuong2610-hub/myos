#include "userlib.h"

static volatile unsigned int worker_done = 0;
static unsigned int thread_stack[1024] __attribute__((aligned(16)));

static void worker(void* argument)
{
    unsigned int value = (unsigned int)argument;
    print("THREAD_WORKER pid=");
    print_num(gettid());
    print(" arg=");
    print_num(value);
    print("\n");
    worker_done = value;
}

// /bin/thread - creates a second task sharing the process address space.
extern "C" int user_main(int argc, char** argv)
{
    (void)argc;
    (void)argv;

    print("THREAD_MAIN pid=");
    print_num(getpid());
    print("\n");

    int tid = thread_create(
        worker,
        (void*)(thread_stack + 1024),
        (void*)0x1234
    );
    if (tid <= 0)
    {
        print("THREAD_FAIL create\n");
        return 1;
    }

    print("THREAD_CREATED tid=");
    print_num((unsigned int)tid);
    print("\n");

    unsigned int spins = 0;
    while (worker_done == 0 && spins < 200000)
    {
        sys_yield();
        spins++;
    }

    if (worker_done != 0x1234)
    {
        print("THREAD_FAIL join\n");
        return 2;
    }

    print("THREAD_OK\n");
    return 0;
}
