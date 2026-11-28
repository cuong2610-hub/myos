#pragma once

#include "sched/wait.h"

// ============================================================
// Anonymous pipes
//
// A pipe is a fixed-size byte ring shared by a reader end and a writer end.
// File descriptors reference a pipe by global id. Reads block when the ring
// is empty and a writer still exists; writes block when the ring is full.
// ============================================================

#define MAX_PIPES 16
#define PIPE_BUFFER_SIZE 4096

struct Pipe
{
    bool in_use;
    unsigned int read_pos;
    unsigned int write_pos;
    unsigned int count;
    unsigned int readers;
    unsigned int writers;
    WaitQueue read_wait;
    WaitQueue write_wait;
    unsigned char buffer[PIPE_BUFFER_SIZE];
};

void pipe_init();
int pipe_create();
void pipe_close_read(int id);
void pipe_close_write(int id);

unsigned int pipe_readable(int id);
unsigned int pipe_writable(int id);
bool pipe_has_readers(int id);
bool pipe_has_writers(int id);
int pipe_read(int id, void* destination, unsigned int size);
int pipe_write(int id, const void* source, unsigned int size);
WaitQueue* pipe_read_queue(int id);
WaitQueue* pipe_write_queue(int id);
void pipe_remove_waiter(int task);

unsigned int pipe_count();
bool pipe_get_info(
    unsigned int index,
    int* id,
    unsigned int* bytes,
    unsigned int* readers,
    unsigned int* writers
);
