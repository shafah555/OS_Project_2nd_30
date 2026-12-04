/* test_stubs.c - Host test stubs for serial output */
#include <stdio.h>
#include <stdarg.h>
#include "types.h"

void serial_init(void) {}
void serial_putc(char c) { putchar(c); }
void serial_puts(const char* str) { if (str) fputs(str, stdout); }
char serial_getc(void) { return 0; }
int serial_has_char(void) { return 0; }

uint32_t g_mock_ticks = 0;
uint32_t timer_get_ticks(void) { return g_mock_ticks; }

void kprintf(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
}
