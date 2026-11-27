#pragma once

void init_heap();
void* kmalloc(unsigned int size);
void kfree(void* pointer);
