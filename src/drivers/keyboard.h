#pragma once

#include "sched/wait.h"

#define KEYBOARD_BUFFER_SIZE 256

#define KEY_NONE  0x00000000
#define KEY_UP    0x00000100
#define KEY_DOWN  0x00000101
#define KEY_LEFT  0x00000102
#define KEY_RIGHT 0x00000103
#define KEY_WHEEL_UP 0x00000104
#define KEY_WHEEL_DOWN 0x00000105

extern volatile int keyboard_buffer[KEYBOARD_BUFFER_SIZE];
extern volatile unsigned int keyboard_head;
extern volatile unsigned int keyboard_tail;
extern volatile unsigned int keyboard_dropped;
extern volatile bool shift_pressed;
extern volatile bool extended_scancode;

extern WaitQueue keyboard_wait_queue;

void keyboard_push(int key);
void keyboard_wait_remove(int task);
char scancode_to_ascii(unsigned char scancode);
bool keyboard_available();
bool keyboard_try_get(int& key);
int keyboard_get();
