#include "drivers/ahci.h"
#include "arch/cpu.h"
#include "drivers/block.h"
#include "drivers/pit.h"
#include "mm/paging.h"
#include "mm/pmm.h"
#include "sched/task.h"

namespace
{

const unsigned int AHCI_MAX_DEVICES = 4;
const unsigned int AHCI_MMIO_BASE = 0xFC000000;
const unsigned int AHCI_MMIO_PAGES = 3;
const unsigned int AHCI_DMA_BASE = 0xFB000000;
const unsigned int AHCI_SECTOR_SIZE = 512;

// HBA registers
const unsigned int HBA_GHC = 0x04;
const unsigned int HBA_PI = 0x0C;

// Port registers (relative to 0x100 + port * 0x80)
const unsigned int PORT_CLB = 0x00;
const unsigned int PORT_CLBU = 0x04;
const unsigned int PORT_FB = 0x08;
const unsigned int PORT_FBU = 0x0C;
const unsigned int PORT_IS = 0x10;
const unsigned int PORT_IE = 0x14;
const unsigned int PORT_CMD = 0x18;
const unsigned int PORT_TFD = 0x20;
const unsigned int PORT_SSTS = 0x28;
const unsigned int PORT_SCTL = 0x2C;
const unsigned int PORT_SERR = 0x30;
const unsigned int PORT_CI = 0x38;

// PxCMD
const unsigned int CMD_ST = 0x0001;
const unsigned int CMD_FRE = 0x0010;
const unsigned int CMD_CR = 0x8000;
const unsigned int CMD_FR = 0x4000;

// PxIS
const unsigned int IS_TFES = 0x40000000;

// PxTFD
const unsigned int TFD_ERR = 0x01;
const unsigned int TFD_BSY = 0x80;

const unsigned int AHCI_TIMEOUT_TICKS = 500;
const unsigned int AHCI_SPIN_LIMIT = 4000000U;

struct AhciPort
{
    unsigned int hba_port;
    unsigned int slot;
    unsigned long long sectors;
    volatile unsigned int reset_gen;
    char model[41];
};

AhciPort ahci_ports[AHCI_MAX_DEVICES];
unsigned int ahci_port_count = 0;
bool ahci_ready = false;
volatile bool ahci_locked = false;
volatile unsigned int ahci_retries = 0;
volatile unsigned int ahci_resets = 0;
volatile unsigned int ahci_reset_failures = 0;
volatile unsigned int ahci_io_errors = 0;
volatile unsigned int ahci_injected_failures = 0;

// Two mapped pages hold the per-slot command lists/FIS buffers and the
// shared command table/DMA sector. Each structure stays inside its page.
unsigned char* ahci_cmd_lists = 0;
unsigned char* ahci_page_b = 0;
unsigned int ahci_cmd_phys = 0;
unsigned int ahci_page_b_phys = 0;

unsigned char* ahci_cmd_list(unsigned int slot)
{
    return ahci_cmd_lists + slot * 1024;
}

unsigned char* ahci_cmd_table()
{
    return ahci_page_b + 1024;
}

unsigned char* ahci_dma_buffer()
{
    return ahci_page_b + 1536;
}

unsigned int ahci_cmd_table_phys()
{
    return ahci_page_b_phys + 1024;
}

unsigned int ahci_dma_phys()
{
    return ahci_page_b_phys + 1536;
}

volatile unsigned int* ahci_mmio = 0;

unsigned int ahci_read(unsigned int offset)
{
    return *(volatile unsigned int*)((unsigned int)ahci_mmio + offset);
}

void ahci_write(unsigned int offset, unsigned int value)
{
    *(volatile unsigned int*)((unsigned int)ahci_mmio + offset) = value;
}

unsigned int port_base(unsigned int port)
{
    return 0x100 + port * 0x80;
}

bool ahci_wait_register(
    unsigned int port,
    unsigned int offset,
    unsigned int mask,
    unsigned int value,
    unsigned int timeout_ticks
)
{
    unsigned int start = timer_ticks;
    unsigned int last_tick = start;
    unsigned int stagnant_spins = 0;
    bool timed = (read_eflags() & 0x200) != 0;
    unsigned int base = port_base(port);

    for (unsigned int spin = 0; timed || spin < AHCI_SPIN_LIMIT; spin++)
    {
        if ((ahci_read(base + offset) & mask) == value)
        {
            return true;
        }
        if (!timed)
        {
            continue;
        }

        unsigned int now = timer_ticks;
        if ((unsigned int)(now - start) >= timeout_ticks)
        {
            return false;
        }
        if (now == last_tick)
        {
            if (++stagnant_spins >= AHCI_SPIN_LIMIT)
            {
                return false;
            }
        }
        else
        {
            last_tick = now;
            stagnant_spins = 0;
        }
        if (scheduler_enabled && (spin & 0x3FFU) == 0x3FFU)
        {
            task_yield();
        }
    }
    return false;
}

bool ahci_wait_command(unsigned int port)
{
    unsigned int base = port_base(port);
    unsigned int start = timer_ticks;
    unsigned int last_tick = start;
    unsigned int stagnant_spins = 0;
    bool timed = (read_eflags() & 0x200) != 0;

    for (unsigned int spin = 0; timed || spin < AHCI_SPIN_LIMIT; spin++)
    {
        unsigned int interrupt_status = ahci_read(base + PORT_IS);
        unsigned int task_file = ahci_read(base + PORT_TFD);
        if (interrupt_status & IS_TFES)
        {
            return false;
        }
        if ((ahci_read(base + PORT_CI) & 1U) == 0)
        {
            return (task_file & (TFD_ERR | 0x20)) == 0;
        }
        if (!timed)
        {
            continue;
        }

        unsigned int now = timer_ticks;
        if ((unsigned int)(now - start) >= AHCI_TIMEOUT_TICKS)
        {
            return false;
        }
        if (now == last_tick)
        {
            if (++stagnant_spins >= AHCI_SPIN_LIMIT)
            {
                return false;
            }
        }
        else
        {
            last_tick = now;
            stagnant_spins = 0;
        }
        if (scheduler_enabled && (spin & 0x3FFU) == 0x3FFU)
        {
            task_yield();
        }
    }
    return false;
}

void ahci_delay_reset()
{
    if ((read_eflags() & 0x200) == 0)
    {
        for (unsigned int spin = 0; spin < 1000000U; spin++)
        {
            asm volatile("pause");
        }
    }
    else
    {
        unsigned int start = timer_ticks;
        unsigned int last_tick = start;
        unsigned int stagnant_spins = 0;
        for (unsigned int spin = 0; spin < AHCI_SPIN_LIMIT; spin++)
        {
            unsigned int now = timer_ticks;
            if ((unsigned int)(now - start) >= 1)
            {
                break;
            }
            if (now == last_tick)
            {
                if (++stagnant_spins >= AHCI_SPIN_LIMIT)
                {
                    break;
                }
            }
            else
            {
                last_tick = now;
                stagnant_spins = 0;
            }
            if (scheduler_enabled && (spin & 0x3FFU) == 0x3FFU)
            {
                task_yield();
            }
        }
    }
}

void ahci_lock()
{
    for (;;)
    {
        unsigned int flags = irq_save();
        if (!ahci_locked)
        {
            ahci_locked = true;
            irq_restore(flags);
            return;
        }
        irq_restore(flags);
        task_yield();
    }
}

void ahci_unlock()
{
    unsigned int flags = irq_save();
    ahci_locked = false;
    irq_restore(flags);
}

unsigned int pci_read32(unsigned char slot, unsigned char func, unsigned char offset)
{
    unsigned int address = 0x80000000U |
        ((unsigned int)slot << 11) |
        ((unsigned int)func << 8) |
        (offset & 0xFC);
    outl(0xCF8, address);
    return inl(0xCFC);
}

void pci_write32(
    unsigned char slot,
    unsigned char func,
    unsigned char offset,
    unsigned int value
)
{
    unsigned int address = 0x80000000U |
        ((unsigned int)slot << 11) |
        ((unsigned int)func << 8) |
        (offset & 0xFC);
    outl(0xCF8, address);
    outl(0xCFC, value);
}

bool ahci_find_controller(unsigned int* bar_out)
{
    // Bus 0 is enough for QEMU and common machines; full enumeration is v3.1.
    for (unsigned char slot = 0; slot < 32; slot++)
    {
        for (unsigned char func = 0; func < 8; func++)
        {
            unsigned int id = pci_read32(slot, func, 0x00);
            if ((id & 0xFFFF) == 0xFFFF)
            {
                continue;
            }

            unsigned int class_code = pci_read32(slot, func, 0x08);
            if ((class_code & 0xFFFFFF00U) != 0x01060100U)
            {
                continue;
            }

            unsigned int bar = pci_read32(slot, func, 0x24);
            if (bar & 0x04)
            {
                unsigned int bar_high = pci_read32(slot, func, 0x28);
                if (bar_high != 0)
                {
                    return false;
                }
            }

            unsigned int address = bar & 0xFFFFFFF0U;
            if (address == 0)
            {
                return false;
            }

            unsigned int command = pci_read32(slot, func, 0x04);
            command |= 0x0006; // memory space + bus master
            pci_write32(slot, func, 0x04, command);

            *bar_out = address;
            return true;
        }
    }

    return false;
}

bool ahci_map(unsigned int bar)
{
    unsigned int page_base = bar & 0xFFFFF000U;
    for (unsigned int i = 0; i < AHCI_MMIO_PAGES; i++)
    {
        if (!page_map_mmio(
                AHCI_MMIO_BASE + i * PAGE_SIZE,
                page_base + i * PAGE_SIZE))
        {
            return false;
        }
    }

    ahci_mmio = (volatile unsigned int*)(AHCI_MMIO_BASE + (bar & 0xFFF));
    return true;
}

bool ahci_map_dma()
{
    unsigned int page_a = alloc_page();
    unsigned int page_b = alloc_page();
    if (page_a == 0 || page_b == 0)
    {
        return false;
    }

    if (!page_map(AHCI_DMA_BASE, page_a) ||
        !page_map(AHCI_DMA_BASE + PAGE_SIZE, page_b))
    {
        return false;
    }

    ahci_cmd_lists = (unsigned char*)AHCI_DMA_BASE;
    ahci_page_b = (unsigned char*)(AHCI_DMA_BASE + PAGE_SIZE);
    ahci_cmd_phys = page_a;
    ahci_page_b_phys = page_b;
    return true;
}

void write32(unsigned char* p, unsigned int value)
{
    p[0] = (unsigned char)(value & 0xFF);
    p[1] = (unsigned char)((value >> 8) & 0xFF);
    p[2] = (unsigned char)((value >> 16) & 0xFF);
    p[3] = (unsigned char)((value >> 24) & 0xFF);
}

void zero_bytes(unsigned char* p, unsigned int length)
{
    for (unsigned int i = 0; i < length; i++)
    {
        p[i] = 0;
    }
}

bool ahci_command(
    unsigned int port,
    unsigned int slot,
    unsigned char command,
    unsigned long long lba,
    unsigned int sector_count,
    bool write,
    bool has_data
)
{
    unsigned int base = port_base(port);

    unsigned char* list = ahci_cmd_list(slot);
    zero_bytes(list, 32);
    unsigned int header = 5 | (1U << 16);
    if (write)
    {
        header |= 0x40;
    }
    write32(list + 0, header);
    write32(list + 4, 0);
    write32(list + 8, ahci_cmd_table_phys());
    write32(list + 12, 0);

    unsigned char* table = ahci_cmd_table();
    zero_bytes(table, 256);
    unsigned char* fis = table;
    fis[0] = 0x27;
    fis[1] = 0x80;
    fis[2] = command;
    fis[3] = 0;
    fis[4] = (unsigned char)(lba & 0xFF);
    fis[5] = (unsigned char)((lba >> 8) & 0xFF);
    fis[6] = (unsigned char)((lba >> 16) & 0xFF);
    fis[7] = 0x40;
    fis[8] = (unsigned char)((lba >> 24) & 0xFF);
    fis[9] = (unsigned char)((lba >> 32) & 0xFF);
    fis[10] = (unsigned char)((lba >> 40) & 0xFF);
    fis[11] = 0;
    fis[12] = (unsigned char)(sector_count & 0xFF);
    fis[13] = (unsigned char)((sector_count >> 8) & 0xFF);

    if (has_data)
    {
        write32(table + 128, ahci_dma_phys());
        write32(table + 132, 0);
        write32(table + 136, 0);
        write32(table + 140, AHCI_SECTOR_SIZE - 1);
    }

    ahci_write(base + PORT_IS, 0xFFFFFFFFU);
    ahci_write(base + PORT_SERR, 0xFFFFFFFFU);

    if (!ahci_wait_register(
            port, PORT_TFD, TFD_BSY, 0, AHCI_TIMEOUT_TICKS))
    {
        return false;
    }

    ahci_write(base + PORT_CI, 1);

    if (!ahci_wait_command(port))
    {
        return false;
    }

    unsigned int tfd = ahci_read(base + PORT_TFD);
    if (tfd & (TFD_ERR | 0x20))
    {
        return false;
    }

    return true;
}

bool ahci_stop_command(unsigned int port)
{
    unsigned int base = port_base(port);
    unsigned int command = ahci_read(base + PORT_CMD);
    command &= ~CMD_ST;
    ahci_write(base + PORT_CMD, command);
    if (!ahci_wait_register(
            port, PORT_CMD, CMD_CR, 0, AHCI_TIMEOUT_TICKS))
    {
        return false;
    }
    return true;
}

bool ahci_port_stop(unsigned int port)
{
    unsigned int base = port_base(port);
    if (!ahci_stop_command(port))
    {
        return false;
    }
    unsigned int command = ahci_read(base + PORT_CMD);
    command &= ~CMD_FRE;
    ahci_write(base + PORT_CMD, command);
    return ahci_wait_register(port, PORT_CMD, CMD_FR, 0, AHCI_TIMEOUT_TICKS);
}

bool ahci_start_command(unsigned int port)
{
    unsigned int base = port_base(port);
    unsigned int command = ahci_read(base + PORT_CMD);
    if ((command & CMD_FRE) == 0)
    {
        command |= CMD_FRE;
        ahci_write(base + PORT_CMD, command);
        if (!ahci_wait_register(
                port, PORT_CMD, CMD_FR, CMD_FR, AHCI_TIMEOUT_TICKS))
        {
            return false;
        }
    }

    command = ahci_read(base + PORT_CMD) | CMD_ST;
    ahci_write(base + PORT_CMD, command);
    return ahci_wait_register(
        port, PORT_CMD, CMD_CR, CMD_CR, AHCI_TIMEOUT_TICKS);
}

bool ahci_port_start(unsigned int port, unsigned int slot)
{
    unsigned int base = port_base(port);
    if ((ahci_read(base + PORT_SSTS) & 0x0F) != 3 ||
        !ahci_port_stop(port))
    {
        return false;
    }

    ahci_write(base + PORT_CLB, ahci_cmd_phys + slot * 1024);
    ahci_write(base + PORT_CLBU, 0);
    ahci_write(base + PORT_FB, ahci_page_b_phys + slot * 256);
    ahci_write(base + PORT_FBU, 0);
    ahci_write(base + PORT_IE, 0);
    ahci_write(base + PORT_IS, 0xFFFFFFFFU);
    ahci_write(base + PORT_SERR, 0xFFFFFFFFU);

    return ahci_start_command(port);
}

bool ahci_reset_port(unsigned int port, unsigned int slot)
{
    AhciPort* info = &ahci_ports[slot];
    unsigned int flags = irq_save();
    info->reset_gen = info->reset_gen + 1;
    ahci_resets = ahci_resets + 1;
    irq_restore(flags);

    unsigned int base = port_base(port);
    ahci_write(base + PORT_IS, 0xFFFFFFFFU);
    ahci_write(base + PORT_SERR, 0xFFFFFFFFU);
    if (!ahci_stop_command(port))
    {
        flags = irq_save();
        ahci_reset_failures = ahci_reset_failures + 1;
        irq_restore(flags);
        return false;
    }

    unsigned int control = ahci_read(base + PORT_SCTL);
    ahci_write(base + PORT_SCTL, (control & ~0x0FU) | 1U);
    ahci_delay_reset();
    ahci_write(base + PORT_SCTL, control & ~0x0FU);

    bool link_ready = ahci_wait_register(
        port, PORT_SSTS, 0x0FU, 3, AHCI_TIMEOUT_TICKS * 2);
    ahci_write(base + PORT_IS, 0xFFFFFFFFU);
    ahci_write(base + PORT_SERR, 0xFFFFFFFFU);
    bool restarted = link_ready;
    restarted = restarted && ahci_wait_register(
        port, PORT_TFD, TFD_BSY | TFD_ERR | 0x08, 0,
        AHCI_TIMEOUT_TICKS);
    restarted = restarted && ahci_start_command(port);
    if (!restarted)
    {
        flags = irq_save();
        ahci_reset_failures = ahci_reset_failures + 1;
        irq_restore(flags);
    }
    return restarted;
}

bool ahci_identify(unsigned int port, unsigned int slot)
{
    if (!ahci_command(port, slot, 0xEC, 0, 0, false, true))
    {
        return false;
    }

    unsigned short* words = (unsigned short*)ahci_dma_buffer();

    // LBA48 is required by the read/write commands used here.
    if ((words[83] & 0x0400) == 0)
    {
        return false;
    }

    unsigned long long sectors =
        (unsigned long long)words[100] |
        ((unsigned long long)words[101] << 16) |
        ((unsigned long long)words[102] << 32) |
        ((unsigned long long)words[103] << 48);

    if (sectors == 0)
    {
        sectors = ((unsigned long long)words[61] << 16) |
                  (unsigned long long)words[60];
    }
    if (sectors == 0)
    {
        return false;
    }

    AhciPort* info = &ahci_ports[slot];
    info->hba_port = port;
    info->slot = slot;
    info->sectors = sectors;

    for (int i = 0; i < 20; i++)
    {
        unsigned short word = words[27 + i];
        info->model[i * 2] = (char)(word >> 8);
        info->model[i * 2 + 1] = (char)(word & 0xFF);
    }
    info->model[40] = '\0';

    for (int i = 39; i >= 0; i--)
    {
        if (info->model[i] == ' ')
        {
            info->model[i] = '\0';
        }
        else
        {
            break;
        }
    }

    return true;
}

bool ahci_transfer(
    unsigned int port,
    unsigned int slot,
    unsigned long long lba,
    unsigned int count,
    void* buffer,
    bool write
)
{
    if (count == 0 || buffer == 0)
    {
        return false;
    }

    unsigned char* cursor = (unsigned char*)buffer;
    unsigned char* dma = ahci_dma_buffer();

    ahci_lock();

    for (unsigned int i = 0; i < count; i++)
    {
        bool completed = false;
        for (unsigned int attempt = 0; attempt <= AHCI_MAX_RETRIES; attempt++)
        {
            unsigned int flags = irq_save();
            bool injected = ahci_injected_failures != 0;
            if (injected)
            {
                ahci_injected_failures = ahci_injected_failures - 1;
            }
            irq_restore(flags);

            completed = !injected;
            if (completed)
            {
                if (write)
                {
                    for (unsigned int b = 0; b < AHCI_SECTOR_SIZE; b++)
                    {
                        dma[b] = cursor[b];
                    }
                }

                completed = ahci_command(
                    port, slot, write ? 0x35 : 0x25,
                    lba + i, 1, write, true);
                if (completed && write)
                {
                    // Push the sector out of the drive's volatile write cache.
                    completed = ahci_command(port, slot, 0xEA, 0, 0, false, false);
                }
                else if (completed)
                {
                    for (unsigned int b = 0; b < AHCI_SECTOR_SIZE; b++)
                    {
                        cursor[b] = dma[b];
                    }
                }
            }

            if (completed)
            {
                break;
            }
            if (attempt == AHCI_MAX_RETRIES)
            {
                (void)ahci_reset_port(port, slot);
                break;
            }
            flags = irq_save();
            ahci_retries = ahci_retries + 1;
            irq_restore(flags);
            if (!ahci_reset_port(port, slot))
            {
                break;
            }
        }

        if (!completed)
        {
            unsigned int flags = irq_save();
            ahci_io_errors = ahci_io_errors + 1;
            irq_restore(flags);
            ahci_unlock();
            return false;
        }

        cursor += AHCI_SECTOR_SIZE;
    }

    ahci_unlock();
    return true;
}

bool ahci_block_read(
    void* ctx,
    unsigned long long lba,
    unsigned int count,
    void* buffer
)
{
    unsigned int encoded = (unsigned int)(unsigned long)ctx;
    return ahci_transfer(encoded >> 8, encoded & 0xFF, lba, count, buffer, false);
}

bool ahci_block_write(
    void* ctx,
    unsigned long long lba,
    unsigned int count,
    const void* buffer
)
{
    unsigned int encoded = (unsigned int)(unsigned long)ctx;
    return ahci_transfer(
        encoded >> 8, encoded & 0xFF, lba, count, (void*)buffer, true
    );
}

} // namespace

void ahci_get_stats(AhciStats* out)
{
    if (out == 0)
    {
        return;
    }
    unsigned int flags = irq_save();
    out->retries = ahci_retries;
    out->resets = ahci_resets;
    out->reset_failures = ahci_reset_failures;
    out->io_errors = ahci_io_errors;
    irq_restore(flags);
}

void ahci_test_fail_next(unsigned int attempts)
{
    unsigned int flags = irq_save();
    ahci_injected_failures = attempts;
    irq_restore(flags);
}

unsigned int ahci_init()
{
    if (ahci_ready)
    {
        return ahci_port_count;
    }
    ahci_ready = true;

    unsigned int bar = 0;
    if (!ahci_find_controller(&bar) || !ahci_map(bar) || !ahci_map_dma())
    {
        return 0;
    }

    unsigned int ghc = ahci_read(HBA_GHC);
    ahci_write(HBA_GHC, ghc | 0x80000000U); // AHCI enable

    unsigned int implemented = ahci_read(HBA_PI);
    unsigned int slot = 0;

    for (unsigned int port = 0; port < 32 && slot < AHCI_MAX_DEVICES; port++)
    {
        if ((implemented & (1U << port)) == 0)
        {
            continue;
        }

        if (!ahci_port_start(port, slot))
        {
            continue;
        }

        if (!ahci_identify(port, slot))
        {
            continue;
        }

        BlockDevice device = {};
        device.name[0] = 'a';
        device.name[1] = 'h';
        device.name[2] = 'c';
        device.name[3] = 'i';
        device.name[4] = (char)('0' + slot);
        device.sectors = ahci_ports[slot].sectors;
        device.max_request = 1;
        device.read = ahci_block_read;
        device.write = ahci_block_write;
        device.reset_gen = &ahci_ports[slot].reset_gen;
        device.ctx = (void*)(unsigned long)((port << 8) | slot);

        if (!block_register(&device))
        {
            continue;
        }

        ahci_port_count++;
        slot++;
    }

    return ahci_port_count;
}
