#include "fs/ustar.h"
#include "lib/string.h"

namespace
{

unsigned int bounded_cstr_len(const char* s, unsigned int max_len)
{
    unsigned int len = 0;
    while (len < max_len && s[len] != '\0')
    {
        len++;
    }
    return len;
}

bool is_zero_block(const unsigned char* block)
{
    for (unsigned int i = 0; i < USTAR_BLOCK_SIZE; i++)
    {
        if (block[i] != 0)
        {
            return false;
        }
    }
    return true;
}

bool copy_bounded(char* dst, unsigned int dst_size, const char* src, unsigned int len)
{
    if (dst == 0 || dst_size == 0 || len >= dst_size)
    {
        return false;
    }
    for (unsigned int i = 0; i < len; i++)
    {
        dst[i] = src[i];
    }
    dst[len] = '\0';
    return true;
}

bool build_header_path(const UstarHeader* header, char* out_path, unsigned int out_size)
{
    unsigned int name_len = bounded_cstr_len(header->name, 100U);
    if (name_len == 0)
    {
        return false;
    }

    unsigned int prefix_len = bounded_cstr_len(header->prefix, 155U);
    char raw[260];
    unsigned int pos = 0;

    if (prefix_len > 0)
    {
        for (unsigned int i = 0; i < prefix_len; i++)
        {
            raw[pos++] = header->prefix[i];
        }
        raw[pos++] = '/';
    }

    for (unsigned int i = 0; i < name_len; i++)
    {
        raw[pos++] = header->name[i];
    }
    raw[pos] = '\0';

    return ustar_normalize_path(raw, out_path, out_size, false);
}

bool validate_header(
    const UstarHeader* header,
    unsigned int offset,
    unsigned int archive_size,
    UstarEntryType& out_type,
    unsigned int& out_size,
    unsigned int& out_aligned_size,
    char* out_path
)
{
    static const char magic_expected[6] = {'u', 's', 't', 'a', 'r', '\0'};
    for (int i = 0; i < 6; i++)
    {
        if (header->magic[i] != magic_expected[i])
        {
            return false;
        }
    }
    if (header->version[0] != '0' || header->version[1] != '0')
    {
        return false;
    }

    unsigned int stored_checksum = 0;
    if (!ustar_parse_octal(header->chksum, 8U, stored_checksum))
    {
        return false;
    }
    if (stored_checksum != ustar_header_checksum(header))
    {
        return false;
    }

    if (header->typeflag == '0' || header->typeflag == '\0')
    {
        out_type = USTAR_TYPE_FILE;
    }
    else if (header->typeflag == '5')
    {
        out_type = USTAR_TYPE_DIR;
    }
    else
    {
        return false;
    }

    unsigned int file_size = 0;
    if (!ustar_parse_octal(header->size, 12U, file_size))
    {
        return false;
    }
    if (out_type == USTAR_TYPE_DIR && file_size != 0)
    {
        return false;
    }

    if (file_size > 0xFFFFFFFFU - (USTAR_BLOCK_SIZE - 1U))
    {
        return false;
    }
    unsigned int aligned = (file_size + (USTAR_BLOCK_SIZE - 1U)) & ~(USTAR_BLOCK_SIZE - 1U);
    unsigned int data_offset = offset + USTAR_BLOCK_SIZE;
    if (data_offset > archive_size || aligned > archive_size - data_offset)
    {
        return false;
    }

    if (!build_header_path(header, out_path, USTAR_MAX_PATH))
    {
        return false;
    }

    out_size = file_size;
    out_aligned_size = aligned;
    return true;
}

} // namespace

bool ustar_normalize_path(
    const char* input,
    char* output,
    unsigned int output_size,
    bool require_leading_slash
)
{
    if (input == 0 || output == 0 || output_size < 2U || input[0] == '\0')
    {
        return false;
    }

    if (require_leading_slash && input[0] != '/')
    {
        return false;
    }

    unsigned int out_len = 0;
    unsigned int i = 0;

    while (input[i] != '\0')
    {
        while (input[i] == '/')
        {
            i++;
        }
        if (input[i] == '\0')
        {
            break;
        }

        unsigned int seg_start = i;
        while (input[i] != '\0' && input[i] != '/')
        {
            i++;
        }
        unsigned int seg_len = i - seg_start;

        if (seg_len == 1 && input[seg_start] == '.')
        {
            continue;
        }
        if (seg_len == 2 && input[seg_start] == '.' && input[seg_start + 1] == '.')
        {
            return false;
        }

        if (out_len + 1U + seg_len >= output_size)
        {
            return false;
        }

        output[out_len++] = '/';
        for (unsigned int j = 0; j < seg_len; j++)
        {
            output[out_len++] = input[seg_start + j];
        }
    }

    if (out_len == 0)
    {
        output[0] = '/';
        output[1] = '\0';
    }
    else
    {
        output[out_len] = '\0';
    }
    return true;
}

bool ustar_parse_octal(
    const char* field,
    unsigned int width,
    unsigned int& out_value
)
{
    if (field == 0 || width == 0)
    {
        return false;
    }

    unsigned int i = 0;
    while (i < width && field[i] == ' ')
    {
        i++;
    }

    if (i == width || field[i] < '0' || field[i] > '7')
    {
        return false;
    }

    unsigned int value = 0;
    while (i < width && field[i] >= '0' && field[i] <= '7')
    {
        unsigned int digit = (unsigned int)(field[i] - '0');
        if (value > (0xFFFFFFFFU - digit) / 8U)
        {
            return false;
        }
        value = value * 8U + digit;
        i++;
    }

    while (i < width)
    {
        if (field[i] != '\0' && field[i] != ' ')
        {
            return false;
        }
        if (field[i] == '\0')
        {
            break;
        }
        i++;
    }

    out_value = value;
    return true;
}

unsigned int ustar_header_checksum(const UstarHeader* header)
{
    const unsigned char* bytes = (const unsigned char*)header;
    unsigned int sum = 0;

    for (unsigned int i = 0; i < USTAR_BLOCK_SIZE; i++)
    {
        if (i >= 148U && i < 156U)
        {
            sum += (unsigned int)' ';
        }
        else
        {
            sum += (unsigned int)bytes[i];
        }
    }

    return sum;
}

bool ustar_init(
    UstarArchive* archive,
    const void* data,
    unsigned int size
)
{
    if (archive == 0)
    {
        return false;
    }

    archive->base = 0;
    archive->size = 0;
    archive->entry_count = 0;
    archive->valid = false;

    if (data == 0 || size < USTAR_BLOCK_SIZE || (size % USTAR_BLOCK_SIZE) != 0)
    {
        return false;
    }

    const unsigned char* bytes = (const unsigned char*)data;
    unsigned int offset = 0;
    unsigned int count = 0;

    while (offset < size)
    {
        if (size - offset < USTAR_BLOCK_SIZE)
        {
            return false;
        }

        const unsigned char* block = bytes + offset;
        if (is_zero_block(block))
        {
            break;
        }

        const UstarHeader* header = (const UstarHeader*)block;
        UstarEntryType type = USTAR_TYPE_FILE;
        unsigned int file_size = 0;
        unsigned int aligned_size = 0;
        char norm_path[USTAR_MAX_PATH];

        if (!validate_header(
                header,
                offset,
                size,
                type,
                file_size,
                aligned_size,
                norm_path
            ))
        {
            return false;
        }

        if (!string_equal(norm_path, "/"))
        {
            count++;
        }

        offset += USTAR_BLOCK_SIZE + aligned_size;
    }

    archive->base = bytes;
    archive->size = size;
    archive->entry_count = count;
    archive->valid = true;
    return true;
}

bool ustar_find(
    const UstarArchive* archive,
    const char* path,
    UstarEntryInfo* out_info
)
{
    if (archive == 0 || !archive->valid || archive->base == 0 ||
        path == 0 || out_info == 0)
    {
        return false;
    }

    char target[USTAR_MAX_PATH];
    if (!ustar_normalize_path(path, target, USTAR_MAX_PATH, true))
    {
        return false;
    }

    if (string_equal(target, "/"))
    {
        out_info->path[0] = '/';
        out_info->path[1] = '\0';
        out_info->type = USTAR_TYPE_DIR;
        out_info->size = 0;
        out_info->data = 0;
        return true;
    }

    unsigned int target_len = bounded_cstr_len(target, USTAR_MAX_PATH);
    bool found = false;
    bool implicit_dir = false;

    unsigned int offset = 0;
    while (offset < archive->size)
    {
        const unsigned char* block = archive->base + offset;
        if (is_zero_block(block))
        {
            break;
        }

        const UstarHeader* header = (const UstarHeader*)block;
        UstarEntryType type = USTAR_TYPE_FILE;
        unsigned int file_size = 0;
        unsigned int aligned_size = 0;
        char entry_path[USTAR_MAX_PATH];

        if (!validate_header(
                header,
                offset,
                archive->size,
                type,
                file_size,
                aligned_size,
                entry_path
            ))
        {
            return false;
        }

        if (string_equal(entry_path, target))
        {
            copy_bounded(out_info->path, USTAR_MAX_PATH, entry_path, target_len);
            out_info->type = type;
            out_info->size = file_size;
            out_info->data = (type == USTAR_TYPE_FILE)
                ? (archive->base + offset + USTAR_BLOCK_SIZE)
                : 0;
            found = true;
        }
        else if (string_starts_with(entry_path, target) &&
                 entry_path[target_len] == '/')
        {
            implicit_dir = true;
        }

        offset += USTAR_BLOCK_SIZE + aligned_size;
    }

    if (found)
    {
        return true;
    }

    if (implicit_dir)
    {
        copy_bounded(out_info->path, USTAR_MAX_PATH, target, target_len);
        out_info->type = USTAR_TYPE_DIR;
        out_info->size = 0;
        out_info->data = 0;
        return true;
    }

    return false;
}

int ustar_list_dir(
    const UstarArchive* archive,
    const char* dir_path,
    UstarDirEntry* out_entries,
    int max_entries
)
{
    if (archive == 0 || !archive->valid || archive->base == 0 ||
        dir_path == 0 || max_entries < 0 ||
        (max_entries > 0 && out_entries == 0))
    {
        return -1;
    }

    UstarEntryInfo dir_info;
    if (!ustar_find(archive, dir_path, &dir_info) ||
        dir_info.type != USTAR_TYPE_DIR)
    {
        return -1;
    }

    unsigned int dir_len = bounded_cstr_len(dir_info.path, USTAR_MAX_PATH);
    bool is_root = string_equal(dir_info.path, "/");

    int count = 0;
    unsigned int offset = 0;

    while (offset < archive->size)
    {
        const unsigned char* block = archive->base + offset;
        if (is_zero_block(block))
        {
            break;
        }

        const UstarHeader* header = (const UstarHeader*)block;
        UstarEntryType type = USTAR_TYPE_FILE;
        unsigned int file_size = 0;
        unsigned int aligned_size = 0;
        char entry_path[USTAR_MAX_PATH];

        if (!validate_header(
                header,
                offset,
                archive->size,
                type,
                file_size,
                aligned_size,
                entry_path
            ))
        {
            return -1;
        }

        if (!string_equal(entry_path, "/") &&
            !string_equal(entry_path, dir_info.path))
        {
            const char* rest = 0;
            if (is_root)
            {
                if (entry_path[0] == '/' && entry_path[1] != '\0')
                {
                    rest = entry_path + 1;
                }
            }
            else if (string_starts_with(entry_path, dir_info.path) &&
                     entry_path[dir_len] == '/')
            {
                rest = entry_path + dir_len + 1;
            }

            if (rest != 0 && rest[0] != '\0')
            {
                unsigned int child_len = 0;
                while (rest[child_len] != '\0' && rest[child_len] != '/')
                {
                    child_len++;
                }

                if (child_len > 0 && child_len < USTAR_MAX_NAME)
                {
                    bool direct_child = (rest[child_len] == '\0');
                    UstarEntryType child_type =
                        direct_child ? type : USTAR_TYPE_DIR;
                    unsigned int child_size =
                        (direct_child && type == USTAR_TYPE_FILE) ? file_size : 0;

                    char child_name[USTAR_MAX_NAME];
                    copy_bounded(child_name, USTAR_MAX_NAME, rest, child_len);

                    int existing = -1;
                    for (int i = 0; i < count; i++)
                    {
                        if (string_equal(out_entries[i].name, child_name))
                        {
                            existing = i;
                            break;
                        }
                    }

                    if (existing >= 0)
                    {
                        if (direct_child)
                        {
                            out_entries[existing].type = child_type;
                            out_entries[existing].size = child_size;
                        }
                    }
                    else if (count < max_entries)
                    {
                        copy_bounded(
                            out_entries[count].name,
                            USTAR_MAX_NAME,
                            child_name,
                            child_len
                        );
                        out_entries[count].type = child_type;
                        out_entries[count].size = child_size;
                        count++;
                    }
                }
            }
        }

        offset += USTAR_BLOCK_SIZE + aligned_size;
    }

    return count;
}
