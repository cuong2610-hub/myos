#pragma once

void init_serial();
bool serial_is_ready();
void serial_put_char(char c);
void serial_write(const char* text);
void serial_write_hex(unsigned int value);
void serial_write_dec(unsigned int value);

// Polled receive path: the UART interrupts stay disabled, so the shell
// drains the receive buffer from its idle loop instead.
bool serial_has_data();
int serial_read_char();
