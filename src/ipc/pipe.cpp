#include "ipc/pipe.h"
#include "lib/string.h"

// ============================================================
// Anonymous pipes
// ============================================================

static Pipe pipes[MAX_PIPES];

void pipe_init()
{
    for (int i = 0; i < MAX_PIPES; i++)
    {
        pipes[i].in_use = false;
        pipes[i].read_pos = 0;
        pipes[i].write_pos = 0;
        pipes[i].count = 0;
        pipes[i].readers = 0;
        pipes[i].writers = 0;
        wait_queue_init(&pipes[i].read_wait);
        wait_queue_init(&pipes[i].write_wait);
    }
}

static Pipe* pipe_get(int id)
{
    if (id < 0 || id >= MAX_PIPES || !pipes[id].in_use)
    {
        return 0;
    }
    return &pipes[id];
}

int pipe_create()
{
    for (int i = 0; i < MAX_PIPES; i++)
    {
        if (!pipes[i].in_use)
        {
            Pipe* pipe = &pipes[i];
            pipe->in_use = true;
            pipe->read_pos = 0;
            pipe->write_pos = 0;
            pipe->count = 0;
            pipe->readers = 1;
            pipe->writers = 1;
            wait_queue_init(&pipe->read_wait);
            wait_queue_init(&pipe->write_wait);
            return i;
        }
    }
    return -1;
}

static void pipe_maybe_destroy(Pipe* pipe)
{
    if (pipe->readers == 0 && pipe->writers == 0)
    {
        wait_queue_wake_all(&pipe->read_wait);
        wait_queue_wake_all(&pipe->write_wait);
        pipe->in_use = false;
        pipe->count = 0;
    }
}

void pipe_close_read(int id)
{
    Pipe* pipe = pipe_get(id);
    if (pipe == 0)
    {
        return;
    }
    if (pipe->readers > 0)
    {
        pipe->readers--;
    }
    // Writers blocked on a full pipe must observe EPIPE once readers vanish.
    wait_queue_wake_all(&pipe->write_wait);
    pipe_maybe_destroy(pipe);
}

void pipe_close_write(int id)
{
    Pipe* pipe = pipe_get(id);
    if (pipe == 0)
    {
        return;
    }
    if (pipe->writers > 0)
    {
        pipe->writers--;
    }
    // Readers blocked on an empty pipe must observe EOF.
    wait_queue_wake_all(&pipe->read_wait);
    pipe_maybe_destroy(pipe);
}

unsigned int pipe_readable(int id)
{
    Pipe* pipe = pipe_get(id);
    return pipe != 0 ? pipe->count : 0;
}

unsigned int pipe_writable(int id)
{
    Pipe* pipe = pipe_get(id);
    return pipe != 0 ? (PIPE_BUFFER_SIZE - pipe->count) : 0;
}

bool pipe_has_readers(int id)
{
    Pipe* pipe = pipe_get(id);
    return pipe != 0 && pipe->readers > 0;
}

bool pipe_has_writers(int id)
{
    Pipe* pipe = pipe_get(id);
    return pipe != 0 && pipe->writers > 0;
}

int pipe_read(int id, void* destination, unsigned int size)
{
    Pipe* pipe = pipe_get(id);
    if (pipe == 0 || destination == 0 || size == 0)
    {
        return 0;
    }

    unsigned char* dst = (unsigned char*)destination;
    unsigned int copied = 0;
    while (copied < size && pipe->count > 0)
    {
        dst[copied++] = pipe->buffer[pipe->read_pos];
        pipe->read_pos = (pipe->read_pos + 1) % PIPE_BUFFER_SIZE;
        pipe->count--;
    }

    if (copied > 0)
    {
        // Space is available again: let blocked writers retry.
        wait_queue_wake_all(&pipe->write_wait);
    }
    return (int)copied;
}

int pipe_write(int id, const void* source, unsigned int size)
{
    Pipe* pipe = pipe_get(id);
    if (pipe == 0 || source == 0 || size == 0)
    {
        return 0;
    }

    const unsigned char* src = (const unsigned char*)source;
    unsigned int copied = 0;
    while (copied < size && pipe->count < PIPE_BUFFER_SIZE)
    {
        pipe->buffer[pipe->write_pos] = src[copied++];
        pipe->write_pos = (pipe->write_pos + 1) % PIPE_BUFFER_SIZE;
        pipe->count++;
    }

    if (copied > 0)
    {
        // Data is available: let blocked readers retry.
        wait_queue_wake_all(&pipe->read_wait);
    }
    return (int)copied;
}

WaitQueue* pipe_read_queue(int id)
{
    Pipe* pipe = pipe_get(id);
    return pipe != 0 ? &pipe->read_wait : 0;
}

WaitQueue* pipe_write_queue(int id)
{
    Pipe* pipe = pipe_get(id);
    return pipe != 0 ? &pipe->write_wait : 0;
}

void pipe_remove_waiter(int task)
{
    for (int i = 0; i < MAX_PIPES; i++)
    {
        if (!pipes[i].in_use)
        {
            continue;
        }
        wait_queue_remove(&pipes[i].read_wait, task);
        wait_queue_remove(&pipes[i].write_wait, task);
    }
}

unsigned int pipe_count()
{
    unsigned int count = 0;
    for (int i = 0; i < MAX_PIPES; i++)
    {
        if (pipes[i].in_use)
        {
            count++;
        }
    }
    return count;
}

bool pipe_get_info(
    unsigned int index,
    int* id,
    unsigned int* bytes,
    unsigned int* readers,
    unsigned int* writers
)
{
    unsigned int seen = 0;
    for (int i = 0; i < MAX_PIPES; i++)
    {
        if (!pipes[i].in_use)
        {
            continue;
        }
        if (seen == index)
        {
            if (id != 0) *id = i;
            if (bytes != 0) *bytes = pipes[i].count;
            if (readers != 0) *readers = pipes[i].readers;
            if (writers != 0) *writers = pipes[i].writers;
            return true;
        }
        seen++;
    }
    return false;
}
