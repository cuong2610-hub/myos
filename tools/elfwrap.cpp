// ============================================================
// elfwrap - wrap a flat i386 image in a minimal ELF32 executable
//
// The userland is linked as a fixed-base PE image (MSYS2 binutils has no
// elf_i386 emulation). This host tool converts the flat binary into a real
// ELF32 ET_EXEC file with one PT_LOAD segment so the kernel loader can parse
// a standard ELF header.
//
// Usage:
//   elfwrap <input.bin> <output.elf> <vaddr> <entry> <memsz>
// ============================================================

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

struct Elf32Header
{
    unsigned char ident[16];
    unsigned short type;
    unsigned short machine;
    unsigned int version;
    unsigned int entry;
    unsigned int phoff;
    unsigned int shoff;
    unsigned int flags;
    unsigned short ehsize;
    unsigned short phentsize;
    unsigned short phnum;
    unsigned short shentsize;
    unsigned short shnum;
    unsigned short shstrndx;
} __attribute__((packed));

struct Elf32ProgramHeader
{
    unsigned int type;
    unsigned int offset;
    unsigned int vaddr;
    unsigned int paddr;
    unsigned int filesz;
    unsigned int memsz;
    unsigned int flags;
    unsigned int align;
} __attribute__((packed));

static bool read_file(
    const char* path,
    std::vector<unsigned char>& data
)
{
    FILE* file = std::fopen(path, "rb");
    if (file == 0)
    {
        return false;
    }
    std::fseek(file, 0, SEEK_END);
    long size = std::ftell(file);
    if (size < 0)
    {
        std::fclose(file);
        return false;
    }
    std::fseek(file, 0, SEEK_SET);
    data.resize((size_t)size);
    if (size > 0 && std::fread(data.data(), 1, (size_t)size, file) != (size_t)size)
    {
        std::fclose(file);
        return false;
    }
    std::fclose(file);
    return true;
}

int main(int argc, char** argv)
{
    if (argc != 6)
    {
        std::fprintf(stderr,
            "usage: %s <input.bin> <output.elf> <vaddr> <entry> <memsz>\n",
            argv[0]);
        return 1;
    }

    std::vector<unsigned char> image;
    if (!read_file(argv[1], image))
    {
        std::fprintf(stderr, "elfwrap: cannot read %s\n", argv[1]);
        return 1;
    }

    unsigned long vaddr = std::strtoul(argv[3], 0, 0);
    unsigned long entry = std::strtoul(argv[4], 0, 0);
    unsigned long memsz = std::strtoul(argv[5], 0, 0);
    unsigned long filesz = image.size();

    if (memsz < filesz)
    {
        memsz = filesz;
    }
    if ((vaddr & 0xFFF) != 0)
    {
        std::fprintf(stderr, "elfwrap: unaligned vaddr\n");
        return 1;
    }
    if (entry < vaddr || entry >= vaddr + memsz)
    {
        std::fprintf(stderr, "elfwrap: entry outside image\n");
        return 1;
    }

    const unsigned int header_size = 0x1000;

    Elf32Header header;
    std::memset(&header, 0, sizeof(header));
    header.ident[0] = 0x7F;
    header.ident[1] = 'E';
    header.ident[2] = 'L';
    header.ident[3] = 'F';
    header.ident[4] = 1;  // ELFCLASS32
    header.ident[5] = 1;  // ELFDATA2LSB
    header.ident[6] = 1;  // EV_CURRENT
    header.type = 2;      // ET_EXEC
    header.machine = 3;   // EM_386
    header.version = 1;
    header.entry = (unsigned int)entry;
    header.phoff = sizeof(Elf32Header);
    header.shoff = 0;
    header.flags = 0;
    header.ehsize = sizeof(Elf32Header);
    header.phentsize = sizeof(Elf32ProgramHeader);
    header.phnum = 1;
    header.shentsize = 0;
    header.shnum = 0;
    header.shstrndx = 0;

    Elf32ProgramHeader program;
    std::memset(&program, 0, sizeof(program));
    program.type = 1;  // PT_LOAD
    program.offset = header_size;
    program.vaddr = (unsigned int)vaddr;
    program.paddr = (unsigned int)vaddr;
    program.filesz = (unsigned int)filesz;
    program.memsz = (unsigned int)memsz;
    program.flags = 7;  // PF_R | PF_W | PF_X
    program.align = 0x1000;

    std::vector<unsigned char> output(header_size, 0);
    std::memcpy(output.data(), &header, sizeof(header));
    std::memcpy(output.data() + sizeof(header), &program, sizeof(program));
    output.insert(output.end(), image.begin(), image.end());

    FILE* file = std::fopen(argv[2], "wb");
    if (file == 0)
    {
        std::fprintf(stderr, "elfwrap: cannot write %s\n", argv[2]);
        return 1;
    }
    bool ok = std::fwrite(output.data(), 1, output.size(), file) == output.size();
    std::fclose(file);

    if (!ok)
    {
        std::fprintf(stderr, "elfwrap: short write\n");
        return 1;
    }
    return 0;
}
