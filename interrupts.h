/* interrupts.h - x86 GDT, IDT, PIC, and PIT Timer Interface */
#ifndef INTERRUPTS_H
#define INTERRUPTS_H

#include "types.h"

#define TIMER_DEFAULT_HZ 100U

typedef void (*timer_tick_cb_t)(void);

void gdt_init(void);
void idt_init(void);
void timer_init(uint32_t freq_hz);
void interrupts_init(uint32_t timer_hz);

void timer_set_callback(timer_tick_cb_t cb);
uint32_t timer_get_ticks(void);

#endif
