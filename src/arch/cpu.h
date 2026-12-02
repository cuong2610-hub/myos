#pragma once

static inline unsigned char inb(unsigned short port)
{
    unsigned char value;
    asm volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static inline void outb(unsigned short port, unsigned char value)
{
    asm volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline unsigned int inl(unsigned short port)
{
    unsigned int value;
    asm volatile("inl %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static inline void outl(unsigned short port, unsigned int value)
{
    asm volatile("outl %0, %1" : : "a"(value), "Nd"(port));
}

static inline unsigned short inw(unsigned short port)
{
    unsigned short value;
    asm volatile("inw %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static inline void outw(unsigned short port, unsigned short value)
{
    asm volatile("outw %0, %1" : : "a"(value), "Nd"(port));
}

static inline void insw(unsigned short port, void* buffer, unsigned int words)
{
    asm volatile("rep insw"
                 : "+D"(buffer), "+c"(words)
                 : "d"(port)
                 : "memory");
}

static inline void outsw(unsigned short port, const void* buffer, unsigned int words)
{
    asm volatile("rep outsw"
                 : "+S"(buffer), "+c"(words)
                 : "d"(port)
                 : "memory");
}

static inline unsigned int read_cr0()
{
    unsigned int value;
    asm volatile("mov %%cr0, %0" : "=r"(value));
    return value;
}

static inline unsigned int read_cr3()
{
    unsigned int value;
    asm volatile("mov %%cr3, %0" : "=r"(value));
    return value;
}

static inline void write_cr3(unsigned int value)
{
    asm volatile("mov %0, %%cr3" : : "r"(value) : "memory");
}

static inline void invlpg(unsigned int address)
{
    asm volatile("invlpg (%0)" : : "r"(address) : "memory");
}

static inline unsigned int read_eflags()
{
    unsigned int flags;
    asm volatile("pushfl; popl %0" : "=r"(flags) : : "memory");
    return flags;
}

static inline unsigned int irq_save()
{
    unsigned int flags;
    asm volatile("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static inline void irq_restore(unsigned int flags)
{
    if (flags & 0x200)
    {
        asm volatile("sti" : : : "memory");
    }
    else
    {
        asm volatile("cli" : : : "memory");
    }
}
