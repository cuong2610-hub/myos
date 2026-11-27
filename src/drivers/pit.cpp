#include "drivers/pit.h"
#include "arch/cpu.h"

// ============================================================
// PIT
// ============================================================

volatile unsigned int timer_ticks = 0;

#define PIT_FREQUENCY 1193182
#define TIMER_FREQUENCY 100

void init_pit()
{
    unsigned int divisor =
        PIT_FREQUENCY / TIMER_FREQUENCY;

    outb(0x43, 0x36);

    outb(
        0x40,
        divisor & 0xFF
    );

    outb(
        0x40,
        (divisor >> 8) & 0xFF
    );
}


