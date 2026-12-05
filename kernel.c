/* kernel.c - Main kernel, subsystem initialization, demos, and Null Process shell */
#include "types.h"
#include "io.h"
#include "serial.h"
#include "string.h"
#include "memory.h"
#include "interrupts.h"
#include "process.h"
#include "scheduler.h"

#define MAX_INPUT        128
#define MANAGED_MEM_SIZE (16U * 1024U * 1024U) /* 16 MB after __kernel_end */

extern uint32_t __kernel_end;

/* --- Demo / Test Worker Processes --- */

static void demo_worker_high_a(void) {
    int32_t pid = process_get_pid();
    void* buf = process_alloc_heap(pid, 128);
    kprintf("[PID %d: workerA] started (prio=%u, heap=%p)\n",
            pid, process_get_priority(pid), buf);

    for (int step = 1; step <= 3; step++) {
        kprintf("[PID %d: workerA] step %d\n", pid, step);
        for (volatile uint32_t d = 0; d < 400000U; d++) { }
        scheduler_yield();
    }
    kprintf("[PID %d: workerA] exiting\n", pid);
}

static void demo_worker_high_b(void) {
    int32_t pid = process_get_pid();
    void* buf = process_alloc_heap(pid, 256);
    kprintf("[PID %d: workerB] started (prio=%u, heap=%p)\n",
            pid, process_get_priority(pid), buf);

    for (int step = 1; step <= 3; step++) {
        kprintf("[PID %d: workerB] step %d\n", pid, step);
        for (volatile uint32_t d = 0; d < 400000U; d++) { }
        scheduler_yield();
    }
    kprintf("[PID %d: workerB] exiting\n", pid);
}

static void demo_worker_low_aging(void) {
    int32_t pid = process_get_pid();
    kprintf("[PID %d: low_aging] finally scheduled! (eff_prio=%u)\n",
            pid, process_get_priority(pid));
    process_sleep(5);
    kprintf("[PID %d: low_aging] woke up from SLEEPING and exiting\n", pid);
}

static int32_t g_ipc_receiver_pid = -1;

static void demo_ipc_receiver(void) {
    int32_t pid = process_get_pid();
    kprintf("[PID %d: ipc_recv] waiting for message (entering BLOCKED)...\n", pid);
    ipc_msg_t msg;
    if (ipc_receive(&msg) == 0) {
        kprintf("[PID %d: ipc_recv] received from PID %d: val=%u, text=\"%s\"\n",
                pid, msg.sender_pid, msg.value, msg.text);
    }
}

static void demo_ipc_sender(void) {
    int32_t pid = process_get_pid();
    kprintf("[PID %d: ipc_send] sending IPC message to PID %d...\n", pid, g_ipc_receiver_pid);
    ipc_send(g_ipc_receiver_pid, 2026U, "Hello via kacchiOS IPC!");
    kprintf("[PID %d: ipc_send] message delivered, exiting\n", pid);
}

static void bg_sleeper_worker(void) {
    int32_t pid = process_get_pid();
    void* mem = process_alloc_heap(pid, 128);
    (void)mem;
    for (int i = 0; i < 10; i++) {
        process_sleep(50);
    }
}

static void wait_for_user_processes(void) {
    while (process_count_by_state(PROC_READY) > 0U ||
           process_count_by_state(PROC_BLOCKED) > 0U ||
           process_count_by_state(PROC_SLEEPING) > 0U) {
        scheduler_yield();
        __asm__ volatile ("hlt");
    }
    process_reap_resources();
}

static void run_mem_selftest(void) {
    kprintf("\n[SELFTEST] Memory Manager...\n");
    void* s1 = alloc_stack(4096);
    void* s2 = alloc_stack(8192);
    void* a = kmalloc(100);
    void* b = kmalloc(200);
    void* c = kmalloc(64);
    kprintf("  Allocated stacks: %p, %p (canary ok=%u)\n",
            s1, s2, (uint32_t)stack_check_canary(s1));
    kprintf("  Allocated heap  : %p, %p, %p\n", a, b, c);
    kfree(b);
    void* best = kmalloc(180);
    kprintf("  Best-fit reuse  : %p (expected %p)\n", best, b);
    kfree(a);
    kfree(c);
    kfree(best);
    free_stack(s1);
    free_stack(s2);
    mem_print_stats();
}

static void run_demo_scheduling(void) {
    kprintf("\n[DEMO] Spawning Round-Robin & Aging processes...\n");
    process_create("workerA", demo_worker_high_a, 5, 4096);
    process_create("workerB", demo_worker_high_b, 5, 4096);
    process_create("low_aging", demo_worker_low_aging, 2, 4096);
    process_print_table();
    wait_for_user_processes();
    kprintf("[DEMO] All demo processes terminated and resources freed.\n");
    process_print_table();
    mem_print_stats();
    scheduler_print_stats();
}

static void run_demo_ipc(void) {
    kprintf("\n[DEMO] Running IPC Send/Receive (BLOCKED -> READY)...\n");
    g_ipc_receiver_pid = process_create("ipc_recv", demo_ipc_receiver, 8, 4096);
    process_create("ipc_send", demo_ipc_sender, 5, 4096);
    wait_for_user_processes();
    kprintf("[DEMO] IPC test complete.\n");
}

static void print_help(void) {
    kprintf("\nAvailable Commands:\n");
    kprintf("  help          - Show this help menu\n");
    kprintf("  mem           - Show Memory Manager statistics\n");
    kprintf("  memtest       - Run stack & heap allocation/deallocation test\n");
    kprintf("  ps            - Show Process Table\n");
    kprintf("  sched         - Show Scheduler policy and statistics\n");
    kprintf("  quantum <n>   - Set scheduler time quantum (ticks)\n");
    kprintf("  aging <n>     - Set aging threshold (ticks)\n");
    kprintf("  spawn <prio>  - Spawn background worker (inspect via ps / kill)\n");
    kprintf("  kill <pid>    - Terminate process by PID and free memory\n");
    kprintf("  demo          - Run Round-Robin + Aging multitasking demo\n");
    kprintf("  ipc           - Run IPC send/receive demo\n");
    kprintf("  test          - Run full in-kernel self-test suite\n");
    kprintf("  ticks         - Show current PIT timer tick count\n");
}

static void handle_command(const char* cmd) {
    if (strcmp(cmd, "help") == 0) {
        print_help();
    } else if (strcmp(cmd, "mem") == 0) {
        mem_print_stats();
    } else if (strcmp(cmd, "memtest") == 0) {
        run_mem_selftest();
    } else if (strcmp(cmd, "ps") == 0) {
        process_reap_resources();
        process_print_table();
    } else if (strcmp(cmd, "sched") == 0) {
        scheduler_print_stats();
    } else if (strcmp(cmd, "ticks") == 0) {
        kprintf("Timer ticks: %u\n", timer_get_ticks());
    } else if (strncmp(cmd, "quantum ", 8) == 0) {
        int q = atoi(cmd + 8);
        if (q > 0 && scheduler_set_quantum((uint32_t)q) == 0) {
            kprintf("Time quantum set to %d ticks.\n", q);
        } else {
            kprintf("Invalid quantum value (1..1000).\n");
        }
    } else if (strncmp(cmd, "aging ", 6) == 0) {
        int a = atoi(cmd + 6);
        if (a > 0 && scheduler_set_aging_threshold((uint32_t)a) == 0) {
            kprintf("Aging threshold set to %d ticks.\n", a);
        } else {
            kprintf("Invalid aging threshold.\n");
        }
    } else if (strncmp(cmd, "spawn ", 6) == 0) {
        int pr = atoi(cmd + 6);
        if (pr <= 0) {
            pr = 4;
        }
        int32_t pid = process_create("bg_worker", bg_sleeper_worker, (uint32_t)pr, 4096);
        if (pid > 0) {
            kprintf("Spawned bg_worker with PID %d (priority %d).\n", pid, pr);
        } else {
            kprintf("Failed to spawn process.\n");
        }
    } else if (strncmp(cmd, "kill ", 5) == 0) {
        int pid = atoi(cmd + 5);
        if (process_kill(pid) == 0) {
            kprintf("Process PID %d terminated and resources freed.\n", pid);
        } else {
            kprintf("Cannot kill PID %d.\n", pid);
        }
    } else if (strcmp(cmd, "demo") == 0) {
        run_demo_scheduling();
    } else if (strcmp(cmd, "ipc") == 0) {
        run_demo_ipc();
    } else if (strcmp(cmd, "test") == 0) {
        run_mem_selftest();
        run_demo_scheduling();
        run_demo_ipc();
        kprintf("\n[SELFTEST] All kernel tests finished.\n");
    } else {
        kprintf("Unknown command: \"%s\" (type 'help')\n", cmd);
    }
}

void kmain(void) {
    char input[MAX_INPUT];
    int pos = 0;

    /* Initialize hardware & core OS subsystems */
    serial_init();
    mem_init((uintptr_t)&__kernel_end, MANAGED_MEM_SIZE);
    scheduler_init(DEFAULT_TIME_QUANTUM, DEFAULT_AGING_THRESHOLD);
    process_init();
    interrupts_init(TIMER_DEFAULT_HZ);
    timer_set_callback(scheduler_tick);
    sti();

    /* Welcome banner */
    kprintf("\n========================================\n");
    kprintf("    kacchiOS - Complete Educational OS\n");
    kprintf("========================================\n");
    kprintf("Memory Pool Start : %p (16 MB managed)\n", (void*)&__kernel_end);
    kprintf("Scheduler Policy  : Priority Round-Robin + Aging\n");
    kprintf("Time Quantum      : %u ticks | Timer: %u Hz\n",
            scheduler_get_quantum(), TIMER_DEFAULT_HZ);
    kprintf("Running null process... Type 'help' for commands.\n\n");

    /* Null Process main shell loop */
    while (1) {
        process_reap_resources();
        serial_puts("kacchiOS> ");
        pos = 0;

        while (1) {
            char c = serial_getc();

            if (c == '\r' || c == '\n') {
                input[pos] = '\0';
                serial_puts("\n");
                break;
            } else if ((c == '\b' || c == 0x7F) && pos > 0) {
                pos--;
                serial_puts("\b \b");
            } else if (c >= 32 && c < 127 && pos < MAX_INPUT - 1) {
                input[pos++] = c;
                serial_putc(c);
            }
        }

        if (pos > 0) {
            handle_command(input);
        }
    }
}
