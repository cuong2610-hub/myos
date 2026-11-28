#pragma once

#include "sched/wait.h"

// ============================================================
// Named message queues
//
// Message queues are kernel objects shared by name, so unrelated processes
// can rendezvous without inheriting file descriptors. Messages are copied
// whole (up to MQ_MESSAGE_SIZE bytes).
// ============================================================

#define MAX_MQUEUES 8
#define MQ_MAX_MESSAGES 8
#define MQ_MESSAGE_SIZE 64
#define MQ_NAME_MAX 32

struct Message
{
    unsigned int size;
    unsigned char data[MQ_MESSAGE_SIZE];
};

struct MessageQueue
{
    bool in_use;
    char name[MQ_NAME_MAX];
    unsigned int refs;
    unsigned int head;
    unsigned int tail;
    unsigned int count;
    WaitQueue send_wait;
    WaitQueue recv_wait;
    Message messages[MQ_MAX_MESSAGES];
};

void mqueue_init();
int mq_open(const char* name);
void mq_close(int id);
bool mq_valid(int id);
bool mq_empty(int id);
bool mq_full(int id);
int mq_send(int id, const void* data, unsigned int size);
int mq_recv(int id, void* data, unsigned int size);
WaitQueue* mq_send_queue(int id);
WaitQueue* mq_recv_queue(int id);
void mqueue_remove_waiter(int task);

unsigned int mq_count();
bool mq_get_info(
    unsigned int index,
    int* id,
    char* name,
    unsigned int name_size,
    unsigned int* messages,
    unsigned int* refs
);
