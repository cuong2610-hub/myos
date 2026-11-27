#pragma once

bool string_equal(const char* a, const char* b);
bool string_starts_with(const char* str, const char* prefix);
bool parse_decimal_argument(const char* command, const char* prefix, unsigned int& value);
