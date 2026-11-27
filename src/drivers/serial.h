#pragma once

void init_serial();
bool serial_is_ready();
void serial_put_char(char c);
void serial_write(const char* text);
void serial_write_hex(unsigned int value);
void serial_write_dec(unsigned int value);
