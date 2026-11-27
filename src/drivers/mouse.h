#pragma once

#include "kernel/config.h"

extern volatile int mouse_x;
extern volatile int mouse_y;
extern volatile int mouse_wheel;
extern volatile int mouse_wheel_delta;
extern volatile unsigned char mouse_buttons;
extern volatile bool mouse_present;
extern volatile bool mouse_wheel_supported;

void init_mouse();
extern "C" void mouse_interrupt_handler();
