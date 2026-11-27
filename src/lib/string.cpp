#include "lib/string.h"

// ============================================================
// String
// ============================================================

bool string_equal(
    const char* a,
    const char* b
)
{
    int i = 0;

    while (
        a[i] != '\0' &&
        b[i] != '\0'
    )
    {
        if (a[i] != b[i])
        {
            return false;
        }

        i++;
    }

    return a[i] == b[i];
}

bool string_starts_with(
    const char* text,
    const char* prefix
)
{
    int i = 0;

    while (prefix[i] != '\0')
    {
        if (text[i] != prefix[i])
        {
            return false;
        }

        i++;
    }

    return true;
}

bool parse_decimal_argument(
    const char* command,
    const char* prefix,
    unsigned int& value
)
{
    int index = 0;
    while (prefix[index] != '\0')
    {
        if (command[index] != prefix[index])
        {
            return false;
        }
        index++;
    }

    if (command[index] == '\0')
    {
        return false;
    }

    unsigned int result = 0;
    while (command[index] != '\0')
    {
        char c = command[index++];
        if (c < '0' || c > '9')
        {
            return false;
        }

        unsigned int digit = (unsigned int)(c - '0');
        if (result > (0xFFFFFFFFU - digit) / 10)
        {
            return false;
        }
        result = result * 10 + digit;
    }

    value = result;
    return true;
}


