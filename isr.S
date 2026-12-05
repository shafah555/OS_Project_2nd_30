/* isr.S - GDT flush, IDT load, exception stubs, and IRQ0 timer stub */
.section .text

.global gdt_flush
.global idt_load
.global isr_default_stub
.global isr_irq0_stub
.global isr_irq_spurious

.extern exception_handler
.extern timer_irq_handler

gdt_flush:
    mov 4(%esp), %eax
    lgdt (%eax)
    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %fs
    mov %ax, %gs
    mov %ax, %ss
    ljmp $0x08, $.flush_cs
.flush_cs:
    ret

idt_load:
    mov 4(%esp), %eax
    lidt (%eax)
    ret

isr_default_stub:
    pusha
    call exception_handler
    popa
    iret

isr_irq0_stub:
    pusha
    call timer_irq_handler
    popa
    iret

isr_irq_spurious:
    pusha
    mov $0x20, %al
    out %al, $0x20
    popa
    iret
