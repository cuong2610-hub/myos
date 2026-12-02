#include "drivers/block.h"
#include "drivers/ata.h"
#include "drivers/ahci.h"

namespace
{

BlockDevice block_devices[BLOCK_MAX_DEVICES];
unsigned int block_device_count = 0;

bool block_transfer(
    const BlockDevice* device,
    unsigned long long lba,
    unsigned int count,
    void* buffer,
    bool write
)
{
    if (device == 0 || device->read == 0 || device->write == 0 ||
        buffer == 0 || count == 0 || device->max_request == 0)
    {
        return false;
    }

    if (lba >= device->sectors || count > device->sectors - lba)
    {
        return false;
    }

    unsigned int remaining = count;
    unsigned long long current = lba;
    unsigned char* cursor = (unsigned char*)buffer;

    while (remaining > 0)
    {
        unsigned int chunk = remaining;
        if (chunk > device->max_request)
        {
            chunk = device->max_request;
        }

        bool ok = write
            ? device->write(device->ctx, current, chunk, cursor)
            : device->read(device->ctx, current, chunk, cursor);
        if (!ok)
        {
            return false;
        }

        remaining -= chunk;
        current += chunk;
        cursor += chunk * 512;
    }

    return true;
}

} // namespace

bool block_register(const BlockDevice* device)
{
    if (device == 0 || device->read == 0 || device->write == 0 ||
        device->sectors == 0 || device->max_request == 0 ||
        block_device_count >= BLOCK_MAX_DEVICES)
    {
        return false;
    }

    BlockDevice* slot = &block_devices[block_device_count++];
    *slot = *device;
    slot->name[7] = '\0';
    return true;
}

unsigned int block_count()
{
    return block_device_count;
}

const BlockDevice* block_get(unsigned int index)
{
    if (index >= block_device_count)
    {
        return 0;
    }
    return &block_devices[index];
}

bool block_read(
    const BlockDevice* device,
    unsigned long long lba,
    unsigned int count,
    void* buffer
)
{
    return block_transfer(device, lba, count, buffer, false);
}

bool block_write(
    const BlockDevice* device,
    unsigned long long lba,
    unsigned int count,
    const void* buffer
)
{
    return block_transfer(device, lba, count, (void*)buffer, true);
}

unsigned int block_init()
{
    ata_init();
    ahci_init();
    return block_device_count;
}
