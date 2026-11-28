#pragma once

// ============================================================
// System service registry
//
// A process registers a named service together with the message queue that
// serves it. Clients look the name up and talk to the queue, giving MyOS a
// simple discoverable service architecture across independent processes.
// ============================================================

#define MAX_SERVICES 8
#define SERVICE_NAME_MAX 32

struct ServiceInfo
{
    char name[SERVICE_NAME_MAX];
    unsigned int pid;
    int queue_id;
    bool in_use;
};

void service_init();
bool service_register(const char* name, int queue_id);
bool service_lookup(const char* name, unsigned int* pid, int* queue_id);
bool service_unregister(const char* name);
void service_remove_pid(unsigned int pid);
unsigned int service_count();
bool service_get_info(unsigned int index, ServiceInfo* out_info);
