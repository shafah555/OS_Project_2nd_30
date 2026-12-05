/* scheduler.h - Priority Round-Robin Scheduler with Configurable Time Quantum & Aging */
#ifndef SCHEDULER_H
#define SCHEDULER_H

#include "types.h"

#define DEFAULT_TIME_QUANTUM    5U
#define DEFAULT_AGING_THRESHOLD 10U

typedef struct scheduler_stats {
    uint32_t total_ticks;
    uint32_t context_switches;
    uint32_t aging_boosts;
    uint32_t time_quantum;
    uint32_t aging_threshold;
    int32_t  current_pid;
} scheduler_stats_t;

void scheduler_init(uint32_t time_quantum, uint32_t aging_threshold);
void scheduler_tick(void);
void scheduler_schedule(void);
void scheduler_yield(void);

/* Configurable time quantum & aging */
int32_t scheduler_set_quantum(uint32_t ticks);
uint32_t scheduler_get_quantum(void);
int32_t scheduler_set_aging_threshold(uint32_t ticks);
uint32_t scheduler_get_aging_threshold(void);

void scheduler_get_stats(scheduler_stats_t* stats);
void scheduler_print_stats(void);

/* Assembly context switch */
extern void ctx_switch(uintptr_t* old_esp, uintptr_t new_esp);

#endif
