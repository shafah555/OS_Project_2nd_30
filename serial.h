/* serial.h - Serial port driver and formatted output interface */
#ifndef SERIAL_H
#define SERIAL_H

#include "types.h"

void serial_init(void);
void serial_putc(char c);
void serial_puts(const char* str);
char serial_getc(void);
int serial_has_char(void);
void kprintf(const char* fmt, ...);

#endif