/* process.c - Process Manager, State Transitions, Utility Functions, and IPC */
#include "process.h"
#include "scheduler.h"
#include "memory.h"
#include "interrupts.h"
#include "io.h"
#include "string.h"
#include "serial.h"

static pcb_t   g_proc_table[MAX_PROCS];
static int32_t g_current_pid = 0;
static uint8_t g_proc_initialized = 0;

#ifndef HOST_TEST
static void process_trampoline(void) {
    sti();
    pcb_t* cur = process_get_current();
    if (cur != NULL && cur->entry != NULL) {
        cur->entry();
    }
    process_exit(0);
}
#endif

static bool is_valid_transition(proc_state_t from, proc_state_t to) {
    if (from == to) {
        return true;
    }
    switch (from) {
        case PROC_UNUSED:
            return (to == PROC_READY || to == PROC_CURRENT);
        case PROC_READY:
            return (to == PROC_CURRENT || to == PROC_TERMINATED ||
                    to == PROC_BLOCKED || to == PROC_SLEEPING);
        case PROC_CURRENT:
            return (to == PROC_READY || to == PROC_TERMINATED ||
                    to == PROC_BLOCKED || to == PROC_SLEEPING);
        case PROC_BLOCKED:
            return (to == PROC_READY || to == PROC_TERMINATED);
        case PROC_SLEEPING:
            return (to == PROC_READY || to == PROC_TERMINATED);
        case PROC_TERMINATED:
            return (to == PROC_UNUSED);
        default:
            return false;
    }
}

void process_init(void) {
    uint32_t flags = irq_save();

    memset(g_proc_table, 0, sizeof(g_proc_table));
    for (int32_t i = 0; i < MAX_PROCS; i++) {
        g_proc_table[i].pid = i;
        g_proc_table[i].state = PROC_UNUSED;
    }

    /* PID 0 is the Null / Idle kernel process running on boot stack */
    pcb_t* null_proc = &g_proc_table[0];
    null_proc->pid = 0;
    strcpy(null_proc->name, "null");
    null_proc->state = PROC_CURRENT;
    null_proc->base_priority = MIN_PRIORITY;
    null_proc->effective_priority = MIN_PRIORITY;
    null_proc->time_slice_rem = scheduler_get_quantum();

    g_current_pid = 0;
    g_proc_initialized = 1;

    irq_restore(flags);
}

int32_t process_create(const char* name, proc_entry_t entry, uint32_t priority, size_t stack_size) {
    if (!g_proc_initialized || entry == NULL) {
        return -1;
    }

    uint32_t flags = irq_save();

    /* Free resources of any previously terminated processes first */
    process_reap_resources();

    /* Find an UNUSED slot; if none, recycle a TERMINATED slot */
    int32_t slot = -1;
    for (int32_t i = 1; i < MAX_PROCS; i++) {
        if (g_proc_table[i].state == PROC_UNUSED) {
            slot = i;
            break;
        }
    }
    if (slot == -1) {
        for (int32_t i = 1; i < MAX_PROCS; i++) {
            if (g_proc_table[i].state == PROC_TERMINATED) {
                slot = i;
                break;
            }
        }
    }
    if (slot == -1) {
        irq_restore(flags);
        return -1;
    }

    if (stack_size == 0) {
        stack_size = DEFAULT_STACK_SIZE;
    }
    void* stack_base = alloc_stack(stack_size);
    if (stack_base == NULL) {
        irq_restore(flags);
        return -1;
    }
    size_t actual_stack_size = stack_get_size(stack_base);

    if (priority < 1U) {
        priority = 1U; /* Priority 0 is reserved for null process */
    }
    if (priority > MAX_PRIORITY) {
        priority = MAX_PRIORITY;
    }

    pcb_t* p = &g_proc_table[slot];
    memset(p, 0, sizeof(pcb_t));
    p->pid = slot;
    if (name != NULL) {
        strncpy(p->name, name, PROC_NAME_LEN - 1);
        p->name[PROC_NAME_LEN - 1] = '\0';
    } else {
        strcpy(p->name, "proc");
    }

    p->state = PROC_READY;
    p->stack_base = stack_base;
    p->stack_size = actual_stack_size;
    p->entry = entry;
    p->base_priority = priority;
    p->effective_priority = priority;
    p->time_slice_rem = scheduler_get_quantum();
    p->created_at_tick = timer_get_ticks();

#ifndef HOST_TEST
    /* Build initial x86 stack frame matching ctx_switch */
    uintptr_t stack_top = ((uintptr_t)stack_base + actual_stack_size) & ~(uintptr_t)15U;
    uint32_t* sp = (uint32_t*)stack_top;

    *(--sp) = (uint32_t)(uintptr_t)process_trampoline; /* return EIP for ret */
    *(--sp) = 0x00000202U;                            /* initial EFLAGS (IF=1) */
    *(--sp) = 0U;                                     /* EBP */
    *(--sp) = 0U;                                     /* EBX */
    *(--sp) = 0U;                                     /* ESI */
    *(--sp) = 0U;                                     /* EDI */

    p->esp = (uintptr_t)sp;
#else
    p->esp = (uintptr_t)stack_base + actual_stack_size;
#endif

    irq_restore(flags);
    return slot;
}

int32_t process_set_state(int32_t pid, proc_state_t new_state) {
    if (!g_proc_initialized || pid < 0 || pid >= MAX_PROCS) {
        return -1;
    }

    uint32_t flags = irq_save();
    pcb_t* p = &g_proc_table[pid];
    if (!is_valid_transition(p->state, new_state)) {
        irq_restore(flags);
        return -1;
    }

    p->state = new_state;
    if (new_state == PROC_READY) {
        p->wait_ticks = 0;
    }
    irq_restore(flags);
    return 0;
}

void process_reap_resources(void) {
    uint32_t flags = irq_save();
    for (int32_t i = 1; i < MAX_PROCS; i++) {
        pcb_t* p = &g_proc_table[i];
        if (p->state == PROC_TERMINATED && i != g_current_pid) {
            if (p->heap_ptr != NULL) {
                kfree(p->heap_ptr);
                p->heap_ptr = NULL;
                p->heap_size = 0;
            }
            if (p->stack_base != NULL) {
                free_stack(p->stack_base);
                p->stack_base = NULL;
                p->stack_size = 0;
            }
        }
    }
    irq_restore(flags);
}

void process_exit(int32_t exit_code) {
    uint32_t flags = irq_save();
    pcb_t* cur = process_get_current();
    if (cur == NULL || cur->pid == 0) {
        irq_restore(flags);
        return; /* Null process never exits */
    }

    cur->exit_code = exit_code;
    cur->state = PROC_TERMINATED;

    /* Free heap block immediately; stack will be reaped after context switch */
    if (cur->heap_ptr != NULL) {
        kfree(cur->heap_ptr);
        cur->heap_ptr = NULL;
        cur->heap_size = 0;
    }

    irq_restore(flags);
    scheduler_schedule();

#ifndef HOST_TEST
    /* Should not return after terminating */
    for (;;) {
        __asm__ volatile ("hlt");
    }
#endif
}

int32_t process_kill(int32_t pid) {
    if (!g_proc_initialized || pid <= 0 || pid >= MAX_PROCS) {
        return -1;
    }

    uint32_t flags = irq_save();
    pcb_t* p = &g_proc_table[pid];
    if (p->state == PROC_UNUSED || p->state == PROC_TERMINATED) {
        irq_restore(flags);
        return -1;
    }

    if (pid == g_current_pid) {
        irq_restore(flags);
        process_exit(-1);
        return 0;
    }

    p->exit_code = -1;
    p->state = PROC_TERMINATED;
    if (p->heap_ptr != NULL) {
        kfree(p->heap_ptr);
        p->heap_ptr = NULL;
        p->heap_size = 0;
    }
    if (p->stack_base != NULL) {
        free_stack(p->stack_base);
        p->stack_base = NULL;
        p->stack_size = 0;
    }

    irq_restore(flags);
    return 0;
}

void process_sleep(uint32_t ticks) {
    if (!g_proc_initialized || ticks == 0) {
        return;
    }
    uint32_t flags = irq_save();
    pcb_t* cur = process_get_current();
    if (cur == NULL || cur->pid == 0) {
        irq_restore(flags);
        return;
    }
    cur->sleep_ticks = ticks;
    cur->state = PROC_SLEEPING;
    irq_restore(flags);

    scheduler_schedule();
}

void* process_alloc_heap(int32_t pid, size_t size) {
    pcb_t* p = process_get_pcb(pid);
    if (p == NULL || p->state == PROC_UNUSED || p->state == PROC_TERMINATED || size == 0) {
        return NULL;
    }
    if (p->heap_ptr != NULL) {
        kfree(p->heap_ptr);
        p->heap_ptr = NULL;
        p->heap_size = 0;
    }
    void* ptr = kmalloc(size);
    if (ptr != NULL) {
        p->heap_ptr = ptr;
        p->heap_size = size;
    }
    return ptr;
}

void process_free_heap(int32_t pid) {
    pcb_t* p = process_get_pcb(pid);
    if (p != NULL && p->heap_ptr != NULL) {
        kfree(p->heap_ptr);
        p->heap_ptr = NULL;
        p->heap_size = 0;
    }
}

pcb_t* process_get_pcb(int32_t pid) {
    if (!g_proc_initialized || pid < 0 || pid >= MAX_PROCS) {
        return NULL;
    }
    return &g_proc_table[pid];
}

pcb_t* process_get_current(void) {
    return process_get_pcb(g_current_pid);
}

int32_t process_get_pid(void) {
    return g_current_pid;
}

void process_set_current_pid(int32_t pid) {
    if (pid >= 0 && pid < MAX_PROCS) {
        g_current_pid = pid;
    }
}

proc_state_t process_get_state(int32_t pid) {
    pcb_t* p = process_get_pcb(pid);
    return (p != NULL) ? p->state : PROC_UNUSED;
}

const char* process_get_name(int32_t pid) {
    pcb_t* p = process_get_pcb(pid);
    if (p == NULL || p->state == PROC_UNUSED) {
        return "UNKNOWN";
    }
    return p->name;
}

uint32_t process_get_priority(int32_t pid) {
    pcb_t* p = process_get_pcb(pid);
    return (p != NULL) ? p->effective_priority : 0;
}

const char* process_state_str(proc_state_t state) {
    switch (state) {
        case PROC_UNUSED:     return "UNUSED";
        case PROC_READY:      return "READY";
        case PROC_CURRENT:    return "CURRENT";
        case PROC_TERMINATED: return "TERMINATED";
        case PROC_BLOCKED:    return "BLOCKED";
        case PROC_SLEEPING:   return "SLEEPING";
        default:              return "UNKNOWN";
    }
}

uint32_t process_count_by_state(proc_state_t state) {
    uint32_t count = 0;
    for (int32_t i = 0; i < MAX_PROCS; i++) {
        if (g_proc_table[i].state == state) {
            count++;
        }
    }
    return count;
}

void process_print_table(void) {
    kprintf("\n--- Process Table (MAX=%d) ---\n", MAX_PROCS);
    kprintf("PID | Name         | State      | Base | Eff | Wait | CPU  | Stack | Heap\n");
    kprintf("----+--------------+------------+------+-----+------+------+-------+-----\n");
    for (int32_t i = 0; i < MAX_PROCS; i++) {
        pcb_t* p = &g_proc_table[i];
        if (p->state == PROC_UNUSED) {
            continue;
        }
        kprintf("%d   | %s | %s | %u    | %u   | %u    | %u    | %u B | %u B\n",
                p->pid,
                p->name,
                process_state_str(p->state),
                p->base_priority,
                p->effective_priority,
                p->wait_ticks,
                p->cpu_ticks,
                (uint32_t)p->stack_size,
                (uint32_t)p->heap_size);
    }
    kprintf("--------------------------------\n");
}

int32_t ipc_send(int32_t dest_pid, uint32_t value, const char* text) {
    if (!g_proc_initialized || dest_pid < 0 || dest_pid >= MAX_PROCS) {
        return -1;
    }

    uint32_t flags = irq_save();
    pcb_t* dest = &g_proc_table[dest_pid];
    if (dest->state == PROC_UNUSED || dest->state == PROC_TERMINATED) {
        irq_restore(flags);
        return -1;
    }

    if (dest->ipc_count >= IPC_QUEUE_SIZE) {
        irq_restore(flags);
        return -1; /* Mailbox full */
    }

    ipc_msg_t* slot = &dest->ipc_queue[dest->ipc_tail];
    slot->sender_pid = g_current_pid;
    slot->value = value;
    if (text != NULL) {
        strncpy(slot->text, text, IPC_MAX_DATA - 1);
        slot->text[IPC_MAX_DATA - 1] = '\0';
    } else {
        slot->text[0] = '\0';
    }

    dest->ipc_tail = (uint8_t)((dest->ipc_tail + 1U) % IPC_QUEUE_SIZE);
    dest->ipc_count++;

    /* Unblock receiver if it was waiting for a message */
    if (dest->state == PROC_BLOCKED) {
        dest->state = PROC_READY;
        dest->wait_ticks = 0;
    }

    irq_restore(flags);
    return 0;
}

int32_t ipc_try_receive(ipc_msg_t* out_msg) {
    if (!g_proc_initialized || out_msg == NULL) {
        return -1;
    }

    uint32_t flags = irq_save();
    pcb_t* cur = process_get_current();
    if (cur == NULL || cur->ipc_count == 0) {
        irq_restore(flags);
        return -1;
    }

    *out_msg = cur->ipc_queue[cur->ipc_head];
    cur->ipc_head = (uint8_t)((cur->ipc_head + 1U) % IPC_QUEUE_SIZE);
    cur->ipc_count--;

    irq_restore(flags);
    return 0;
}

int32_t ipc_receive(ipc_msg_t* out_msg) {
    if (!g_proc_initialized || out_msg == NULL) {
        return -1;
    }

    for (;;) {
        uint32_t flags = irq_save();
        pcb_t* cur = process_get_current();
        if (cur == NULL) {
            irq_restore(flags);
            return -1;
        }
        if (cur->ipc_count > 0) {
            *out_msg = cur->ipc_queue[cur->ipc_head];
            cur->ipc_head = (uint8_t)((cur->ipc_head + 1U) % IPC_QUEUE_SIZE);
            cur->ipc_count--;
            irq_restore(flags);
            return 0;
        }

        /* Null process cannot block indefinitely */
        if (cur->pid == 0) {
            irq_restore(flags);
            return -1;
        }

        cur->state = PROC_BLOCKED;
        irq_restore(flags);
        scheduler_schedule();
    }
}

uint8_t ipc_pending_count(int32_t pid) {
    pcb_t* p = process_get_pcb(pid);
    return (p != NULL) ? p->ipc_count : 0;
}
