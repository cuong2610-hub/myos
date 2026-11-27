#pragma once

void init_idt();
void pic_remap();

extern "C" void interrupt_handler();
extern "C" unsigned int exception_handler(
    unsigned int vector,
    unsigned int error_code,
    unsigned int saved_esp
);
