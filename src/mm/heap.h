#pragma once

void init_heap();
void* kmalloc(unsigned int size);
void kfree(void* pointer);
unsigned int heap_used_pages();
unsigned int heap_free_pages();
