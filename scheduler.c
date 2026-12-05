/* scheduler.c - Priority Round-Robin Scheduler with Aging and Configurable Time Quantum */
#include "scheduler.h"
#include "process.h"
#include "io.h"
#include "serial.h"

static uint32_t g_time_quantum = DEFAULT_TIME_QUANTUM;
static uint32_t g_aging_threshold = DEFAULT_AGING_THRESHOLD;
static uint32_t g_total_ticks = 0;
static uint32_t g_ctx_switches = 0;
static uint32_t g_aging_boosts = 0;
static uint8_t  g_sched_initialized = 0;

void scheduler_init(uint32_t time_quantum, uint32_t aging_threshold) {
    uint32_t flags = irq_save();
    g_time_quantum = (time_quantum > 0U) ? time_quantum : DEFAULT_TIME_QUANTUM;
    g_aging_threshold = (aging_threshold > 0U) ? aging_threshold : DEFAULT_AGING_THRESHOLD;
    g_total_ticks = 0;
    g_ctx_switches = 0;
    g_aging_boosts = 0;
    g_sched_initialized = 1;
    irq_restore(flags);
}

int32_t scheduler_set_quantum(uint32_t ticks) {
    if (ticks == 0U || ticks > 1000U) {
        return -1;
    }
    uint32_t flags = irq_save();
    g_time_quantum = ticks;
    pcb_t* cur = process_get_current();
    if (cur != NULL && cur->time_slice_rem > ticks) {
        cur->time_slice_rem = ticks;
    }
    irq_restore(flags);
    return 0;
}

uint32_t scheduler_get_quantum(void) {
    return g_time_quantum;
}

int32_t scheduler_set_aging_threshold(uint32_t ticks) {
    if (ticks == 0U || ticks > 10000U) {
        return -1;
    }
    uint32_t flags = irq_save();
    g_aging_threshold = ticks;
    irq_restore(flags);
    return 0;
}

uint32_t scheduler_get_aging_threshold(void) {
    return g_aging_threshold;
}

static int32_t select_next_pid(int32_t cur_pid) {
    int32_t  best_pid = -1;
    uint32_t best_prio = 0;

    /* Round-robin scan starting after cur_pid so equal-priority processes rotate */
    for (int32_t offset = 1; offset <= MAX_PROCS; offset++) {
        int32_t idx = (cur_pid + offset) % MAX_PROCS;
        pcb_t* p = process_get_pcb(idx);
        if (p == NULL || p->state != PROC_READY) {
            continue;
        }
        if (best_pid == -1 || p->effective_priority > best_prio) {
            best_pid = idx;
            best_prio = p->effective_priority;
        }
    }
    return best_pid;
}

void scheduler_tick(void) {
    if (!g_sched_initialized) {
        return;
    }

    uint32_t flags = irq_save();
    g_total_ticks++;

    int32_t cur_pid = process_get_pid();
    pcb_t* cur = process_get_current();
    uint8_t need_resched = 0;
    uint32_t highest_ready_prio = 0;

    for (int32_t i = 0; i < MAX_PROCS; i++) {
        pcb_t* p = process_get_pcb(i);
        if (p == NULL || p->state == PROC_UNUSED || p->state == PROC_TERMINATED) {
            continue;
        }

        if (p->state == PROC_SLEEPING) {
            if (p->sleep_ticks > 0U) {
                p->sleep_ticks--;
            }
            if (p->sleep_ticks == 0U) {
                p->state = PROC_READY;
                p->wait_ticks = 0;
            }
        }

        if (p->state == PROC_READY) {
            if (i != 0) { /* Do not age the Null process */
                p->wait_ticks++;
                if (p->wait_ticks >= g_aging_threshold) {
                    if (p->effective_priority < MAX_PRIORITY) {
                        p->effective_priority++;
                        g_aging_boosts++;
                    }
                    p->wait_ticks = 0;
                }
            }
            if (p->effective_priority > highest_ready_prio) {
                highest_ready_prio = p->effective_priority;
            }
        }
    }

    if (cur != NULL && cur->state == PROC_CURRENT) {
        cur->cpu_ticks++;
        if (cur->time_slice_rem > 0U) {
            cur->time_slice_rem--;
        }
        if (cur->time_slice_rem == 0U) {
            need_resched = 1;
        } else if (highest_ready_prio > cur->effective_priority) {
            /* Preempt if a ready process now outranks current (e.g. via aging or wakeup) */
            need_resched = 1;
        }
    } else {
        need_resched = 1;
    }

    (void)cur_pid;
    irq_restore(flags);

    if (need_resched) {
        scheduler_schedule();
    }
}

void scheduler_schedule(void) {
    if (!g_sched_initialized) {
        return;
    }

    uint32_t flags = irq_save();

    /* Reclaim memory of previously terminated processes */
    process_reap_resources();

    int32_t cur_pid = process_get_pid();
    pcb_t* cur = process_get_current();

    /* If current is still runnable, temporarily put it in READY for uniform selection */
    if (cur != NULL && cur->state == PROC_CURRENT) {
        cur->state = PROC_READY;
        cur->effective_priority = cur->base_priority;
        cur->wait_ticks = 0;
    }

    int32_t next_pid = select_next_pid(cur_pid);
    if (next_pid == -1) {
        /* Fallback to current/null */
        next_pid = 0;
    }

    pcb_t* next = process_get_pcb(next_pid);
    if (next == NULL) {
        irq_restore(flags);
        return;
    }

    next->state = PROC_CURRENT;
    next->time_slice_rem = g_time_quantum;
    next->wait_ticks = 0;

    if (cur == NULL || next_pid == cur_pid) {
        process_set_current_pid(next_pid);
        irq_restore(flags);
        return;
    }

    process_set_current_pid(next_pid);
    g_ctx_switches++;

#ifndef HOST_TEST
    ctx_switch(&cur->esp, next->esp);
#endif

    irq_restore(flags);
}

void scheduler_yield(void) {
    scheduler_schedule();
}

void scheduler_get_stats(scheduler_stats_t* stats) {
    if (stats == NULL) {
        return;
    }
    uint32_t flags = irq_save();
    stats->total_ticks = g_total_ticks;
    stats->context_switches = g_ctx_switches;
    stats->aging_boosts = g_aging_boosts;
    stats->time_quantum = g_time_quantum;
    stats->aging_threshold = g_aging_threshold;
    stats->current_pid = process_get_pid();
    irq_restore(flags);
}

void scheduler_print_stats(void) {
    scheduler_stats_t st;
    scheduler_get_stats(&st);
    kprintf("\n--- Scheduler Stats ---\n");
    kprintf("Policy           : Priority Round-Robin + Aging\n");
    kprintf("Current PID      : %d\n", st.current_pid);
    kprintf("Time Quantum     : %u ticks\n", st.time_quantum);
    kprintf("Aging Threshold  : %u ticks\n", st.aging_threshold);
    kprintf("Total Ticks      : %u\n", st.total_ticks);
    kprintf("Context Switches : %u\n", st.context_switches);
    kprintf("Aging Boosts     : %u\n", st.aging_boosts);
    kprintf("-----------------------\n");
}
