/* serial.c - Serial port driver (COM1) and kprintf */
#include "serial.h"
#include "io.h"

#define COM1 0x3F8   /* I/O port base address for COM1 */

void serial_init(void) {
    outb(COM1 + 1, 0x00);    /* Disable interrupts */
    outb(COM1 + 3, 0x80);    /* Enable DLAB (set baud rate divisor) */
    outb(COM1 + 0, 0x03);    /* Divisor low byte (38400 baud) */
    outb(COM1 + 1, 0x00);    /* Divisor high byte */
    outb(COM1 + 3, 0x03);    /* 8 bits, no parity, 1 stop bit */
    outb(COM1 + 2, 0xC7);    /* Enable FIFO, clear, 14-byte threshold */
    outb(COM1 + 4, 0x0B);    /* IRQs enabled, RTS/DSR set */
}

static int is_transmit_empty(void) {
    return inb(COM1 + 5) & 0x20;
}

void serial_putc(char c) {
    if (c == '\n') {
        serial_putc('\r');  /* Add carriage return */
    }
    while (!is_transmit_empty());
    outb(COM1, c);
}

void serial_puts(const char* str) {
    if (!str) {
        return;
    }
    while (*str) {
        serial_putc(*str++);
    }
}

static int serial_received(void) {
    return inb(COM1 + 5) & 0x01;
}

int serial_has_char(void) {
    return serial_received() != 0;
}

char serial_getc(void) {
    while (!serial_received());
    return inb(COM1);
}

static void print_uint(uint32_t val, uint32_t base, int uppercase) {
    char buf[32];
    const char* digits = uppercase ? "0123456789ABCDEF" : "0123456789abcdef";
    int i = 0;

    if (val == 0) {
        serial_putc('0');
        return;
    }
    while (val > 0) {
        buf[i++] = digits[val % base];
        val /= base;
    }
    while (i > 0) {
        serial_putc(buf[--i]);
    }
}

static void print_int(int32_t val) {
    if (val < 0) {
        serial_putc('-');
        /* Handle INT32_MIN safely without signed overflow */
        print_uint((uint32_t)(-(val + 1)) + 1U, 10, 0);
    } else {
        print_uint((uint32_t)val, 10, 0);
    }
}

void kprintf(const char* fmt, ...) {
    uint32_t flags = irq_save();
    __builtin_va_list args;
    __builtin_va_start(args, fmt);

    while (*fmt) {
        if (*fmt != '%') {
            serial_putc(*fmt++);
            continue;
        }
        fmt++;
        if (*fmt == '\0') {
            break;
        }
        switch (*fmt) {
            case 's': {
                const char* s = __builtin_va_arg(args, const char*);
                serial_puts(s ? s : "(null)");
                break;
            }
            case 'c': {
                char c = (char)__builtin_va_arg(args, int);
                serial_putc(c);
                break;
            }
            case 'd': {
                int32_t v = __builtin_va_arg(args, int32_t);
                print_int(v);
                break;
            }
            case 'u': {
                uint32_t v = __builtin_va_arg(args, uint32_t);
                print_uint(v, 10, 0);
                break;
            }
            case 'x': {
                uint32_t v = __builtin_va_arg(args, uint32_t);
                print_uint(v, 16, 0);
                break;
            }
            case 'X': {
                uint32_t v = __builtin_va_arg(args, uint32_t);
                print_uint(v, 16, 1);
                break;
            }
            case 'p': {
                uint32_t v = (uint32_t)__builtin_va_arg(args, void*);
                serial_puts("0x");
                print_uint(v, 16, 0);
                break;
            }
            case '%':
                serial_putc('%');
                break;
            default:
                serial_putc('%');
                serial_putc(*fmt);
                break;
        }
        fmt++;
    }

    __builtin_va_end(args);
    irq_restore(flags);
}
