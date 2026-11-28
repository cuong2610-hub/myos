#include "userlib.h"

// /bin/hello - first standalone ELF32 Ring 3 program.
extern "C" int user_main(int argc, char** argv)
{
    print("Hello from /bin/hello (ELF32 Ring 3)!\n");

    print("argc=");
    print_num((unsigned int)argc);
    if (argc > 0 && argv != 0 && argv[0] != 0)
    {
        print(" argv[0]=");
        print(argv[0]);
    }
    print("\n");

    print("PID=");
    print_num(getpid());
    print(" PPID=");
    print_num(getppid());
    print("\n");

    int fd = open_file("/readme.txt");
    if (fd < 0)
    {
        print("hello: cannot open /readme.txt\n");
        return 1;
    }

    print("--- /readme.txt ---\n");
    char buffer[96];
    int count = 0;
    while ((count = read_file(fd, buffer, sizeof(buffer))) > 0)
    {
        write_buffer(buffer, (unsigned int)count);
    }
    close_file(fd);
    print("--- end ---\n");

    return 0;
}
