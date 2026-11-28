#include "userlib.h"

// /bin/fault - verifies that a Ring 3 page fault kills only the process.
extern "C" int user_main(int argc, char** argv)
{
    (void)argc;
    (void)argv;

    print("ELF_FAULT_START\n");

    volatile unsigned int* kernel_pointer = (volatile unsigned int*)0x00010000;
    *kernel_pointer = 0xDEADBEEF;

    print("ELF_FAULT_SURVIVED\n");
    return 1;
}
