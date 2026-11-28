#include "ipc/mqueue.h"
#include "lib/string.h"

// ============================================================
// Named message queues
// ============================================================

static MessageQueue queues[MAX_MQUEUES];

static void copy_name(char* destination, unsigned int size, const char* source)
{
    unsigned int i = 0;
    if (size == 0)
    {
        return;
    }
    if (source != 0)
    {
        while (i + 1 < size && source[i] != '\0')
        {
            destination[i] = source[i];
            i++;
        }
    }
    destination[i] = '\0';
}

void mqueue_init()
{
    for (int i = 0; i < MAX_MQUEUES; i++)
    {
        queues[i].in_use = false;
        queues[i].name[0] = '\0';
        queues[i].refs = 0;
        queues[i].head = 0;
        queues[i].tail = 0;
        queues[i].count = 0;
        wait_queue_init(&queues[i].send_wait);
        wait_queue_init(&queues[i].recv_wait);
    }
}

static MessageQueue* queue_get(int id)
{
    if (id < 0 || id >= MAX_MQUEUES || !queues[id].in_use)
    {
        return 0;
    }
    return &queues[id];
}

int mq_open(const char* name)
{
    if (name == 0 || name[0] == '\0')
    {
        return -1;
    }

    char normalized[MQ_NAME_MAX];
    copy_name(normalized, sizeof(normalized), name);

    for (int i = 0; i < MAX_MQUEUES; i++)
    {
        if (queues[i].in_use &&
            string_equal(queues[i].name, normalized))
        {
            queues[i].refs++;
            return i;
        }
    }

    for (int i = 0; i < MAX_MQUEUES; i++)
    {
        if (!queues[i].in_use)
        {
            MessageQueue* queue = &queues[i];
            queue->in_use = true;
            copy_name(queue->name, sizeof(queue->name), normalized);
            queue->refs = 1;
            queue->head = 0;
            queue->tail = 0;
            queue->count = 0;
            wait_queue_init(&queue->send_wait);
            wait_queue_init(&queue->recv_wait);
            return i;
        }
    }
    return -1;
}

void mq_close(int id)
{
    MessageQueue* queue = queue_get(id);
    if (queue == 0)
    {
        return;
    }
    if (queue->refs > 0)
    {
        queue->refs--;
    }
    if (queue->refs == 0)
    {
        // Unblock waiters so they can observe the closed queue.
        wait_queue_wake_all(&queue->send_wait);
        wait_queue_wake_all(&queue->recv_wait);
        queue->in_use = false;
        queue->count = 0;
        queue->head = 0;
        queue->tail = 0;
        queue->name[0] = '\0';
    }
}

bool mq_valid(int id)
{
    return queue_get(id) != 0;
}

bool mq_empty(int id)
{
    MessageQueue* queue = queue_get(id);
    return queue == 0 || queue->count == 0;
}

bool mq_full(int id)
{
    MessageQueue* queue = queue_get(id);
    return queue != 0 && queue->count >= MQ_MAX_MESSAGES;
}

int mq_send(int id, const void* data, unsigned int size)
{
    MessageQueue* queue = queue_get(id);
    if (queue == 0 || data == 0 || size > MQ_MESSAGE_SIZE)
    {
        return -1;
    }
    if (queue->count >= MQ_MAX_MESSAGES)
    {
        return -1;
    }

    Message* message = &queue->messages[queue->tail];
    message->size = size;
    const unsigned char* src = (const unsigned char*)data;
    for (unsigned int i = 0; i < size; i++)
    {
        message->data[i] = src[i];
    }
    queue->tail = (queue->tail + 1) % MQ_MAX_MESSAGES;
    queue->count++;

    wait_queue_wake_all(&queue->recv_wait);
    return (int)size;
}

int mq_recv(int id, void* data, unsigned int size)
{
    MessageQueue* queue = queue_get(id);
    if (queue == 0 || data == 0)
    {
        return -1;
    }
    if (queue->count == 0)
    {
        return -1;
    }

    Message* message = &queue->messages[queue->head];
    unsigned int copy = message->size;
    if (copy > size)
    {
        copy = size;
    }
    unsigned char* dst = (unsigned char*)data;
    for (unsigned int i = 0; i < copy; i++)
    {
        dst[i] = message->data[i];
    }
    queue->head = (queue->head + 1) % MQ_MAX_MESSAGES;
    queue->count--;

    wait_queue_wake_all(&queue->send_wait);
    return (int)copy;
}

WaitQueue* mq_send_queue(int id)
{
    MessageQueue* queue = queue_get(id);
    return queue != 0 ? &queue->send_wait : 0;
}

WaitQueue* mq_recv_queue(int id)
{
    MessageQueue* queue = queue_get(id);
    return queue != 0 ? &queue->recv_wait : 0;
}

void mqueue_remove_waiter(int task)
{
    for (int i = 0; i < MAX_MQUEUES; i++)
    {
        if (!queues[i].in_use)
        {
            continue;
        }
        wait_queue_remove(&queues[i].send_wait, task);
        wait_queue_remove(&queues[i].recv_wait, task);
    }
}

unsigned int mq_count()
{
    unsigned int count = 0;
    for (int i = 0; i < MAX_MQUEUES; i++)
    {
        if (queues[i].in_use)
        {
            count++;
        }
    }
    return count;
}

bool mq_get_info(
    unsigned int index,
    int* id,
    char* name,
    unsigned int name_size,
    unsigned int* messages,
    unsigned int* refs
)
{
    unsigned int seen = 0;
    for (int i = 0; i < MAX_MQUEUES; i++)
    {
        if (!queues[i].in_use)
        {
            continue;
        }
        if (seen == index)
        {
            if (id != 0) *id = i;
            if (name != 0) copy_name(name, name_size, queues[i].name);
            if (messages != 0) *messages = queues[i].count;
            if (refs != 0) *refs = queues[i].refs;
            return true;
        }
        seen++;
    }
    return false;
}
