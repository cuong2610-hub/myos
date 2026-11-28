#include "userlib.h"

// /bin/ipcclient - discovers the echo service, notifies it, and exchanges a
// message with the independent server process.
extern "C" int user_main(int argc, char** argv)
{
    (void)argc;
    (void)argv;

    unsigned int server_pid = 0;
    unsigned int queue_id = 0;
    unsigned int tries = 0;
    while (sys_service_lookup("demo.echo", &server_pid, &queue_id) != 1 &&
           tries < 100)
    {
        sys_sleep(20);
        tries++;
    }
    if (server_pid == 0)
    {
        print("IPC_CLIENT_FAIL lookup\n");
        return 1;
    }
    print("IPC_CLIENT_SERVER_PID=");
    print_num(server_pid);
    print("\n");

    if (sys_sigsend(server_pid, USER_SIGUSR1) != 0)
    {
        print("IPC_CLIENT_FAIL sigsend\n");
        return 2;
    }
    print("IPC_CLIENT_NOTIFIED\n");

    int request = sys_mq_open("demo.requests");
    int reply = sys_mq_open("demo.replies");
    if (request < 0 || reply < 0)
    {
        print("IPC_CLIENT_FAIL open\n");
        return 3;
    }

    const char message[] = "PING";
    if (sys_mq_send(request, message, sizeof(message) - 1) < 0)
    {
        print("IPC_CLIENT_FAIL send\n");
        sys_mq_close(reply);
        sys_mq_close(request);
        return 4;
    }
    print("IPC_CLIENT_SENT\n");

    char buffer[64];
    int count = sys_mq_recv(reply, buffer, sizeof(buffer));
    if (count <= 0)
    {
        print("IPC_CLIENT_FAIL recv\n");
        sys_mq_close(reply);
        sys_mq_close(request);
        return 5;
    }
    print("IPC_CLIENT_REPLY=");
    write_buffer(buffer, (unsigned int)count);
    print("\n");

    UserProcessInfo info;
    if (sys_process_info(server_pid, &info) == 0)
    {
        print("IPC_CLIENT_SERVER_STATE=");
        print_num(info.state);
        print("\n");
    }

    sys_mq_close(reply);
    sys_mq_close(request);
    return 0;
}
