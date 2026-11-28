#include "userlib.h"

// /bin/ipcserver - registers a named echo service, waits for a notification
// from a client, then serves one request over a message queue.
extern "C" int user_main(int argc, char** argv)
{
    (void)argc;
    (void)argv;

    int request = sys_mq_open("demo.requests");
    int reply = sys_mq_open("demo.replies");
    if (request < 0 || reply < 0)
    {
        print("IPC_SERVER_FAIL open\n");
        return 1;
    }

    if (sys_service_register("demo.echo", request) != 0)
    {
        print("IPC_SERVER_FAIL register\n");
        sys_mq_close(reply);
        sys_mq_close(request);
        return 2;
    }
    print("IPC_SERVER_READY\n");

    // A client notification is delivered through the cooperative signal
    // path. Signals sent before this call are queued and consumed here.
    unsigned int signal = 0;
    unsigned int received = sys_sigwait(
        USER_SIGNAL_BIT(USER_SIGUSR1),
        15000U,
        &signal
    );
    if (received == 0)
    {
        print("IPC_SERVER_FAIL sigwait\n");
        sys_service_unregister("demo.echo");
        sys_mq_close(reply);
        sys_mq_close(request);
        return 3;
    }
    print("IPC_SERVER_SIGNAL=");
    print_num(signal);
    print("\n");

    char buffer[64];
    int count = sys_mq_recv(request, buffer, sizeof(buffer));
    if (count <= 0)
    {
        print("IPC_SERVER_FAIL recv\n");
        sys_service_unregister("demo.echo");
        sys_mq_close(reply);
        sys_mq_close(request);
        return 4;
    }
    print("IPC_SERVER_GOT=");
    write_buffer(buffer, (unsigned int)count);
    print("\n");

    char response[64];
    unsigned int size = 0;
    const char prefix[] = "ECHO:";
    for (unsigned int i = 0; i < sizeof(prefix) - 1; i++)
    {
        response[size++] = prefix[i];
    }
    for (int i = 0; i < count && size < sizeof(response); i++)
    {
        response[size++] = buffer[i];
    }

    if (sys_mq_send(reply, response, size) < 0)
    {
        print("IPC_SERVER_FAIL send\n");
        sys_service_unregister("demo.echo");
        sys_mq_close(reply);
        sys_mq_close(request);
        return 5;
    }
    print("IPC_SERVER_SENT\n");

    sys_service_unregister("demo.echo");
    sys_mq_close(reply);
    sys_mq_close(request);
    return 0;
}
