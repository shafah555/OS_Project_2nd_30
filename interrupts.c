/* interrupts.c - x86 GDT, IDT, 8259 PIC remapping, and PIT timer */
#include "interrupts.h"
#include "io.h"
#include "serial.h"

#define GDT_ENTRIES 3
#define IDT_ENTRIES 256

#define PIC1_CMD    0x20
#define PIC1_DATA   0x21
#define PIC2_CMD    0xA0
#define PIC2_DATA   0xA1
#define PIC_EOI     0x20

#define PIT_CH0     0x40
#define PIT_CMD     0x43
#define PIT_BASE_HZ 1193180U

typedef struct __attribute__((packed)) gdt_entry {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_mid;
    uint8_t  access;
    uint8_t  granularity;
    uint8_t  base_high;
} gdt_entry_t;

typedef struct __attribute__((packed)) gdt_ptr {
    uint16_t limit;
    uint32_t base;
} gdt_ptr_t;

typedef struct __attribute__((packed)) idt_entry {
    uint16_t base_low;
    uint16_t selector;
    uint8_t  zero;
    uint8_t  flags;
    uint16_t base_high;
} idt_entry_t;

typedef struct __attribute__((packed)) idt_ptr {
    uint16_t limit;
    uint32_t base;
} idt_ptr_t;

extern void gdt_flush(uint32_t gdt_ptr_addr);
extern void idt_load(uint32_t idt_ptr_addr);
extern void isr_default_stub(void);
extern void isr_irq0_stub(void);
extern void isr_irq_spurious(void);

static gdt_entry_t g_gdt[GDT_ENTRIES];
static gdt_ptr_t   g_gdt_ptr;
static idt_entry_t g_idt[IDT_ENTRIES];
static idt_ptr_t   g_idt_ptr;

static volatile uint32_t g_ticks = 0;
static timer_tick_cb_t   g_tick_cb = NULL;

static void gdt_set_gate(int idx, uint32_t base, uint32_t limit, uint8_t access, uint8_t gran) {
    g_gdt[idx].base_low    = (uint16_t)(base & 0xFFFFU);
    g_gdt[idx].base_mid    = (uint8_t)((base >> 16) & 0xFFU);
    g_gdt[idx].base_high   = (uint8_t)((base >> 24) & 0xFFU);
    g_gdt[idx].limit_low   = (uint16_t)(limit & 0xFFFFU);
    g_gdt[idx].granularity = (uint8_t)(((limit >> 16) & 0x0FU) | (gran & 0xF0U));
    g_gdt[idx].access      = access;
}

static void idt_set_gate(uint8_t num, uint32_t base, uint16_t sel, uint8_t flags) {
    g_idt[num].base_low  = (uint16_t)(base & 0xFFFFU);
    g_idt[num].base_high = (uint16_t)((base >> 16) & 0xFFFFU);
    g_idt[num].selector  = sel;
    g_idt[num].zero      = 0;
    g_idt[num].flags     = flags;
}

static void pic_remap(void) {
    /* Start initialization in cascade mode */
    outb(PIC1_CMD, 0x11);
    io_wait();
    outb(PIC2_CMD, 0x11);
    io_wait();

    /* Remap IRQ0..7 -> 0x20..0x27, IRQ8..15 -> 0x28..0x2F */
    outb(PIC1_DATA, 0x20);
    io_wait();
    outb(PIC2_DATA, 0x28);
    io_wait();

    outb(PIC1_DATA, 0x04);
    io_wait();
    outb(PIC2_DATA, 0x02);
    io_wait();

    outb(PIC1_DATA, 0x01);
    io_wait();
    outb(PIC2_DATA, 0x01);
    io_wait();

    /* Unmask only IRQ0 (timer) on Master PIC; mask all on Slave PIC */
    outb(PIC1_DATA, 0xFE);
    outb(PIC2_DATA, 0xFF);
}

void gdt_init(void) {
    g_gdt_ptr.limit = (uint16_t)(sizeof(g_gdt) - 1U);
    g_gdt_ptr.base  = (uint32_t)&g_gdt;

    gdt_set_gate(0, 0, 0, 0, 0);                /* Null descriptor */
    gdt_set_gate(1, 0, 0xFFFFFFFFU, 0x9A, 0xCF); /* Kernel Code (0x08) */
    gdt_set_gate(2, 0, 0xFFFFFFFFU, 0x92, 0xCF); /* Kernel Data (0x10) */

    gdt_flush((uint32_t)&g_gdt_ptr);
}

void idt_init(void) {
    g_idt_ptr.limit = (uint16_t)(sizeof(g_idt) - 1U);
    g_idt_ptr.base  = (uint32_t)&g_idt;

    for (uint32_t i = 0; i < IDT_ENTRIES; i++) {
        idt_set_gate((uint8_t)i, (uint32_t)isr_default_stub, 0x08, 0x8E);
    }

    pic_remap();

    /* Maskable hardware IRQs */
    for (uint8_t i = 32; i < 48; i++) {
        idt_set_gate(i, (uint32_t)isr_irq_spurious, 0x08, 0x8E);
    }
    idt_set_gate(32, (uint32_t)isr_irq0_stub, 0x08, 0x8E);

    idt_load((uint32_t)&g_idt_ptr);
}

void timer_init(uint32_t freq_hz) {
    if (freq_hz == 0) {
        freq_hz = TIMER_DEFAULT_HZ;
    }
    uint32_t divisor = PIT_BASE_HZ / freq_hz;
    if (divisor == 0) {
        divisor = 1;
    }
    if (divisor > 0xFFFFU) {
        divisor = 0xFFFFU;
    }

    outb(PIT_CMD, 0x36); /* Channel 0, lobyte/hibyte, square wave */
    outb(PIT_CH0, (uint8_t)(divisor & 0xFFU));
    outb(PIT_CH0, (uint8_t)((divisor >> 8) & 0xFFU));
}

void interrupts_init(uint32_t timer_hz) {
    g_ticks = 0;
    gdt_init();
    idt_init();
    timer_init(timer_hz);
}

void timer_set_callback(timer_tick_cb_t cb) {
    uint32_t flags = irq_save();
    g_tick_cb = cb;
    irq_restore(flags);
}

uint32_t timer_get_ticks(void) {
    return g_ticks;
}

void exception_handler(void) {
    serial_puts("\n[KERNEL PANIC] Unhandled CPU Exception!\n");
    for (;;) {
        __asm__ volatile ("cli; hlt");
    }
}

void timer_irq_handler(void) {
    g_ticks++;
    /* Acknowledge PIC before potential context switch */
    outb(PIC1_CMD, PIC_EOI);
    if (g_tick_cb != NULL) {
        g_tick_cb();
    }
}
