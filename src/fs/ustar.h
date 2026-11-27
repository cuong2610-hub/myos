#pragma once

#define USTAR_BLOCK_SIZE 512U
#define USTAR_MAX_PATH   256U
#define USTAR_MAX_NAME   100U

enum UstarEntryType
{
    USTAR_TYPE_FILE = 1,
    USTAR_TYPE_DIR  = 2
};

struct UstarHeader
{
    char name[100];
    char mode[8];
    char uid[8];
    char gid[8];
    char size[12];
    char mtime[12];
    char chksum[8];
    char typeflag;
    char linkname[100];
    char magic[6];
    char version[2];
    char uname[32];
    char gname[32];
    char devmajor[8];
    char devminor[8];
    char prefix[155];
    char pad[12];
} __attribute__((packed));

struct UstarArchive
{
    const unsigned char* base;
    unsigned int size;
    unsigned int entry_count;
    bool valid;
};

struct UstarEntryInfo
{
    char path[USTAR_MAX_PATH];
    UstarEntryType type;
    unsigned int size;
    const unsigned char* data;
};

struct UstarDirEntry
{
    char name[USTAR_MAX_NAME];
    UstarEntryType type;
    unsigned int size;
};

bool ustar_normalize_path(
    const char* input,
    char* output,
    unsigned int output_size,
    bool require_leading_slash
);

bool ustar_parse_octal(
    const char* field,
    unsigned int width,
    unsigned int& out_value
);

unsigned int ustar_header_checksum(const UstarHeader* header);

bool ustar_init(
    UstarArchive* archive,
    const void* data,
    unsigned int size
);

bool ustar_find(
    const UstarArchive* archive,
    const char* path,
    UstarEntryInfo* out_info
);

int ustar_list_dir(
    const UstarArchive* archive,
    const char* dir_path,
    UstarDirEntry* out_entries,
    int max_entries
);
