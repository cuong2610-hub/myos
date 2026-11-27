#pragma once

extern "C" unsigned int syscall_handler(unsigned int saved_esp);
extern "C" unsigned int dispatch_syscall(unsigned int saved_esp);

extern volatile int user_demo_x;
extern volatile int user_demo_y;
