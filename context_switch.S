/* context_switch.S - x86 32-bit callee-saved context switch */
.section .text
.global ctx_switch

/* void ctx_switch(uintptr_t* old_esp, uintptr_t new_esp) */
ctx_switch:
    mov 4(%esp), %eax      /* eax = &old_pcb->esp */
    mov 8(%esp), %edx      /* edx = new_pcb->esp  */

    pushfl
    push %ebp
    push %ebx
    push %esi
    push %edi

    mov %esp, (%eax)       /* save current stack pointer */
    mov %edx, %esp         /* switch to next process stack */

    pop %edi
    pop %esi
    pop %ebx
    pop %ebp
    popfl
    ret
