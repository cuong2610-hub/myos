#include "drivers/ata.h"
#include "arch/cpu.h"
#include "drivers/block.h"
#include "drivers/pit.h"
#include "sched/task.h"

namespace
{

struct AtaBus
{
    unsigned short io;
    unsigned short ctrl;
};

const AtaBus ata_buses[2] = {
    { 0x1F0, 0x3F6 },
    { 0x170, 0x376 }
};

AtaDriveInfo ata_drives[ATA_MAX_DRIVES];
bool ata_ready = false;
const unsigned int ATA_WAIT_TIMEOUT_TICKS = 50;
const unsigned int ATA_WAIT_SPIN_LIMIT = 4000000U;
volatile unsigned int ata_reset_generation[2] = { 0, 0 };
volatile unsigned int ata_retries = 0;
volatile unsigned int ata_resets = 0;
volatile unsigned int ata_reset_failures = 0;
volatile unsigned int ata_io_errors = 0;
volatile unsigned int ata_injected_failures = 0;

// One lock per channel: drives 0/1 share bus 0, drives 2/3 share bus 1.
// shortcut: a task killed while preempted inside a transfer dies holding the
// lock and hangs later disk I/O; fixing that needs a kernel-critical-section
// guard in task_kill (shared with vfs_lock) - upgrade when user tasks get
// killable disk I/O paths.
volatile bool ata_channel_locked[2] = { false, false };
bool last_transfer_irqs_enabled = false;

void ata_lock(int bus)
{
    for (;;)
    {
        unsigned int flags = irq_save();
        if (!ata_channel_locked[bus])
        {
            ata_channel_locked[bus] = true;
            irq_restore(flags);
            return;
        }
        irq_restore(flags);
        // Another task is mid-command on this channel. Yield instead of
        // spinning with interrupts off, so the timer keeps running.
        task_yield();
    }
}

void ata_unlock(int bus)
{
    unsigned int flags = irq_save();
    ata_channel_locked[bus] = false;
    irq_restore(flags);
}

void ata_delay_400ns(unsigned short ctrl)
{
    for (int i = 0; i < 4; i++)
    {
        (void)inb(ctrl);
    }
}

bool ata_select(int drive);

// Waits for BSY to clear. Unlike ata_wait(), a latched ERR from an earlier
// command is ignored; issuing the next command clears it.
bool ata_wait_idle(unsigned short ctrl)
{
    unsigned int start = timer_ticks;
    unsigned int last_tick = start;
    unsigned int stagnant_spins = 0;
    bool timed = (read_eflags() & 0x200) != 0;
    for (unsigned int spin = 0; timed || spin < ATA_WAIT_SPIN_LIMIT; spin++)
    {
        unsigned char status = inb(ctrl);
        if ((status & 0x80) == 0)
        {
            return status != 0 && status != 0xFF;
        }
        if (timed)
        {
            unsigned int now = timer_ticks;
            if ((unsigned int)(now - start) >= ATA_WAIT_TIMEOUT_TICKS)
            {
                return false;
            }
            if (now == last_tick)
            {
                if (++stagnant_spins >= ATA_WAIT_SPIN_LIMIT)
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
    }
    return false;
}

bool ata_reset_bus(int bus, int drive)
{
    unsigned short ctrl = ata_buses[bus].ctrl;
    unsigned int flags = irq_save();
    ata_reset_generation[bus] = ata_reset_generation[bus] + 1;
    ata_resets = ata_resets + 1;
    irq_restore(flags);

    outb(ctrl, 0x04);
    for (int i = 0; i < 20; i++)
    {
        (void)inb(ctrl);
    }
    outb(ctrl, 0x00);
    ata_delay_400ns(ctrl);

    bool ok = ata_select(drive) && ata_wait_idle(ctrl);
    if (!ok)
    {
        flags = irq_save();
        ata_reset_failures = ata_reset_failures + 1;
        irq_restore(flags);
    }
    return ok;
}

// Polls the alternate status register until the drive leaves BSY and reaches
// the requested status bits. Returns false on ERR, DF, or timeout. Checking
// ERR/DF before the success test matters when want is 0: a completion wait
// that only tests BSY would report success after a failed command.
bool ata_wait(unsigned short ctrl, unsigned char want)
{
    unsigned int start = timer_ticks;
    unsigned int last_tick = start;
    unsigned int stagnant_spins = 0;
    bool timed = (read_eflags() & 0x200) != 0;
    for (unsigned int spin = 0; timed || spin < ATA_WAIT_SPIN_LIMIT; spin++)
    {
        unsigned char status = inb(ctrl);
        if (timed)
        {
            unsigned int now = timer_ticks;
            if ((unsigned int)(now - start) >= ATA_WAIT_TIMEOUT_TICKS)
            {
                return false;
            }
            if (now == last_tick)
            {
                if (++stagnant_spins >= ATA_WAIT_SPIN_LIMIT)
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
        if (status & 0x80)
        {
            continue;
        }
        if (status & 0x21)
        {
            return false;
        }
        if ((status & want) == want)
        {
            return true;
        }
    }
    return false;
}

bool ata_select(int drive)
{
    unsigned short io = ata_buses[drive / 2].io;
    unsigned short ctrl = ata_buses[drive / 2].ctrl;

    outb(io + 6, (unsigned char)(0xE0 | ((drive & 1) << 4)));
    ata_delay_400ns(ctrl);

    // Floating bus reads 0xFF when no drive answers.
    return inb(ctrl) != 0xFF;
}

void ata_identify(int drive)
{
    AtaDriveInfo* info = &ata_drives[drive];
    info->present = false;
    info->size_sectors = 0;
    info->model[0] = '\0';

    if (!ata_select(drive))
    {
        return;
    }

    unsigned short io = ata_buses[drive / 2].io;
    unsigned short ctrl = ata_buses[drive / 2].ctrl;

    outb(io + 2, 0);
    outb(io + 3, 0);
    outb(io + 4, 0);
    outb(io + 5, 0);
    outb(io + 7, 0xEC);

    unsigned char status = inb(ctrl);
    if (status == 0)
    {
        return;
    }

    if (!ata_wait(ctrl, 0))
    {
        return;
    }

    // Non-zero LBA mid/high after IDENTIFY means ATAPI/SATA, not plain ATA.
    if (inb(io + 4) != 0 || inb(io + 5) != 0)
    {
        return;
    }

    if (!ata_wait(ctrl, 0x08))
    {
        return;
    }

    unsigned short words[256];
    insw(io, words, 256);

    info->present = true;
    info->size_sectors =
        ((unsigned int)words[61] << 16) | (unsigned int)words[60];

    for (int i = 0; i < 20; i++)
    {
        unsigned short word = words[27 + i];
        info->model[i * 2] = (char)(word >> 8);
        info->model[i * 2 + 1] = (char)(word & 0xFF);
    }
    info->model[40] = '\0';

    // Trim trailing spaces from the fixed-width ATA string.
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
}

bool ata_transfer(
    int drive,
    unsigned int lba,
    unsigned char count,
    void* buffer,
    bool write
)
{
    if (!ata_ready || drive < 0 || drive >= ATA_MAX_DRIVES ||
        !ata_drives[drive].present || count == 0 || buffer == 0)
    {
        return false;
    }

    const AtaDriveInfo& info = ata_drives[drive];

    // LBA28 has 28 address bits; anything above would be truncated and alias
    // onto an unrelated sector. `lba + count` must also stay addressable.
    if (lba >= 0x10000000U || count > 0x10000000U - lba)
    {
        return false;
    }

    // Reject transfers that run past the end of the drive before issuing a
    // command, so a bad LBA cannot touch whatever sits outside it.
    if (lba >= info.size_sectors || count > info.size_sectors - lba)
    {
        return false;
    }

    unsigned short io = ata_buses[drive / 2].io;
    unsigned short ctrl = ata_buses[drive / 2].ctrl;

    int bus = drive / 2;
    ata_lock(bus);
    last_transfer_irqs_enabled = (read_eflags() & 0x200) != 0;

    bool ok = false;
    for (unsigned int attempt = 0; attempt <= ATA_MAX_RETRIES; attempt++)
    {
        unsigned int flags = irq_save();
        bool injected = ata_injected_failures != 0;
        if (injected)
        {
            ata_injected_failures = ata_injected_failures - 1;
        }
        irq_restore(flags);

        if (!injected)
        {
            outb(io + 6, (unsigned char)(0xE0 | ((drive & 1) << 4) |
                                         ((lba >> 24) & 0x0F)));
            ata_delay_400ns(ctrl);

            if (ata_wait_idle(ctrl))
            {
                outb(io + 2, count);
                outb(io + 3, (unsigned char)(lba & 0xFF));
                outb(io + 4, (unsigned char)((lba >> 8) & 0xFF));
                outb(io + 5, (unsigned char)((lba >> 16) & 0xFF));
                outb(io + 7, write ? 0x30 : 0x20);

                unsigned short* ptr = (unsigned short*)buffer;
                ok = true;
                for (unsigned char sector = 0; sector < count; sector++)
                {
                    if (!ata_wait(ctrl, 0x08))
                    {
                        ok = false;
                        break;
                    }

                    if (write)
                    {
                        outsw(io, ptr, 256);
                    }
                    else
                    {
                        insw(io, ptr, 256);
                    }

                    ptr += 256;
                    ata_delay_400ns(ctrl);
                }

                if (ok)
                {
                    // Do not let the caller start the next command while busy.
                    ata_delay_400ns(ctrl);
                    ok = ata_wait(ctrl, 0);
                }

                // FLUSH CACHE makes completed sector writes durable.
                if (ok && write)
                {
                    outb(io + 7, 0xE7);
                    ata_delay_400ns(ctrl);
                    ok = ata_wait(ctrl, 0);
                }
            }
        }

        if (ok)
        {
            break;
        }
        if (attempt == ATA_MAX_RETRIES)
        {
            (void)ata_reset_bus(bus, drive);
            break;
        }
        flags = irq_save();
        ata_retries = ata_retries + 1;
        irq_restore(flags);
        if (!ata_reset_bus(bus, drive))
        {
            break;
        }
    }

    if (!ok)
    {
        unsigned int flags = irq_save();
        ata_io_errors = ata_io_errors + 1;
        irq_restore(flags);
    }

    ata_unlock(bus);
    return ok;
}

} // namespace

bool ata_last_transfer_irqs_enabled()
{
    return last_transfer_irqs_enabled;
}

void ata_get_stats(AtaStats* out)
{
    if (out == 0)
    {
        return;
    }
    unsigned int flags = irq_save();
    out->retries = ata_retries;
    out->resets = ata_resets;
    out->reset_failures = ata_reset_failures;
    out->io_errors = ata_io_errors;
    irq_restore(flags);
}

const volatile unsigned int* ata_get_reset_gen(int drive)
{
    if (drive < 0 || drive >= ATA_MAX_DRIVES)
    {
        return 0;
    }
    return &ata_reset_generation[drive / 2];
}

void ata_test_fail_next(unsigned int attempts)
{
    unsigned int flags = irq_save();
    ata_injected_failures = attempts;
    irq_restore(flags);
}

namespace
{

bool ata_block_read(
    void* ctx,
    unsigned long long lba,
    unsigned int count,
    void* buffer
)
{
    if (lba > 0xFFFFFFFFULL || count > 255)
    {
        return false;
    }
    return ata_read_sectors(
        (int)(unsigned long)ctx,
        (unsigned int)lba,
        (unsigned char)count,
        buffer
    );
}

bool ata_block_write(
    void* ctx,
    unsigned long long lba,
    unsigned int count,
    const void* buffer
)
{
    if (lba > 0xFFFFFFFFULL || count > 255)
    {
        return false;
    }
    return ata_write_sectors(
        (int)(unsigned long)ctx,
        (unsigned int)lba,
        (unsigned char)count,
        buffer
    );
}

void ata_register_block_devices()
{
    for (int i = 0; i < ATA_MAX_DRIVES; i++)
    {
        if (!ata_drives[i].present)
        {
            continue;
        }

        BlockDevice device = {};
        device.name[0] = 'a';
        device.name[1] = 't';
        device.name[2] = 'a';
        device.name[3] = (char)('0' + i);
        device.sectors = ata_drives[i].size_sectors;
        device.max_request = 255;
        device.read = ata_block_read;
        device.write = ata_block_write;
        device.reset_gen = &ata_reset_generation[i / 2];
        device.ctx = (void*)(unsigned long)i;
        block_register(&device);
    }
}

} // namespace

bool ata_init()
{
    if (ata_ready)
    {
        return true;
    }

    for (int i = 0; i < ATA_MAX_DRIVES; i++)
    {
        ata_identify(i);
    }

    ata_ready = true;
    ata_register_block_devices();
    return ata_drives[0].present || ata_drives[1].present ||
           ata_drives[2].present || ata_drives[3].present;
}

const AtaDriveInfo* ata_get_drive(int index)
{
    if (index < 0 || index >= ATA_MAX_DRIVES)
    {
        return 0;
    }
    return &ata_drives[index];
}

bool ata_read_sectors(
    int drive,
    unsigned int lba,
    unsigned char count,
    void* buffer
)
{
    return ata_transfer(drive, lba, count, buffer, false);
}

bool ata_write_sectors(
    int drive,
    unsigned int lba,
    unsigned char count,
    const void* buffer
)
{
    return ata_transfer(drive, lba, count, (void*)buffer, true);
}
