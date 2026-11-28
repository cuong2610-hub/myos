#include "kernel/service.h"
#include "sched/task.h"
#include "lib/string.h"

// ============================================================
// System service registry
// ============================================================

static ServiceInfo services[MAX_SERVICES];

static void copy_service_name(char* destination, const char* source)
{
    unsigned int i = 0;
    if (source != 0)
    {
        while (i + 1 < SERVICE_NAME_MAX && source[i] != '\0')
        {
            destination[i] = source[i];
            i++;
        }
    }
    destination[i] = '\0';
}

void service_init()
{
    for (int i = 0; i < MAX_SERVICES; i++)
    {
        services[i].in_use = false;
        services[i].name[0] = '\0';
        services[i].pid = 0;
        services[i].queue_id = -1;
    }
}

bool service_register(const char* name, int queue_id)
{
    if (name == 0 || name[0] == '\0' || queue_id < 0)
    {
        return false;
    }

    char normalized[SERVICE_NAME_MAX];
    copy_service_name(normalized, name);

    unsigned int pid = task_current_tgid();
    if (pid <= 1)
    {
        return false;
    }

    for (int i = 0; i < MAX_SERVICES; i++)
    {
        if (services[i].in_use &&
            string_equal(services[i].name, normalized))
        {
            services[i].pid = pid;
            services[i].queue_id = queue_id;
            return true;
        }
    }

    for (int i = 0; i < MAX_SERVICES; i++)
    {
        if (!services[i].in_use)
        {
            services[i].in_use = true;
            copy_service_name(services[i].name, normalized);
            services[i].pid = pid;
            services[i].queue_id = queue_id;
            return true;
        }
    }
    return false;
}

bool service_lookup(const char* name, unsigned int* pid, int* queue_id)
{
    if (name == 0)
    {
        return false;
    }

    for (int i = 0; i < MAX_SERVICES; i++)
    {
        if (services[i].in_use &&
            string_equal(services[i].name, name))
        {
            if (pid != 0) *pid = services[i].pid;
            if (queue_id != 0) *queue_id = services[i].queue_id;
            return true;
        }
    }
    return false;
}

bool service_unregister(const char* name)
{
    if (name == 0)
    {
        return false;
    }
    for (int i = 0; i < MAX_SERVICES; i++)
    {
        if (services[i].in_use &&
            string_equal(services[i].name, name))
        {
            services[i].in_use = false;
            services[i].name[0] = '\0';
            services[i].pid = 0;
            services[i].queue_id = -1;
            return true;
        }
    }
    return false;
}

void service_remove_pid(unsigned int pid)
{
    for (int i = 0; i < MAX_SERVICES; i++)
    {
        if (services[i].in_use && services[i].pid == pid)
        {
            services[i].in_use = false;
            services[i].name[0] = '\0';
            services[i].pid = 0;
            services[i].queue_id = -1;
        }
    }
}

unsigned int service_count()
{
    unsigned int count = 0;
    for (int i = 0; i < MAX_SERVICES; i++)
    {
        if (services[i].in_use)
        {
            count++;
        }
    }
    return count;
}

bool service_get_info(unsigned int index, ServiceInfo* out_info)
{
    unsigned int seen = 0;
    for (int i = 0; i < MAX_SERVICES; i++)
    {
        if (!services[i].in_use)
        {
            continue;
        }
        if (seen == index)
        {
            if (out_info != 0)
            {
                *out_info = services[i];
            }
            return true;
        }
        seen++;
    }
    return false;
}
