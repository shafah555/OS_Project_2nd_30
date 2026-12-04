/* test_proc_sched.c - Unit tests for Process Manager, Scheduler, Aging, and IPC */
#include <stdio.h>
#include <assert.h>
#include <stdint.h>
#include "memory.h"
#include "process.h"
#include "scheduler.h"
#include "string.h"

extern uint32_t g_mock_ticks;
static uint8_t fake_ram[1024 * 1024];

static void dummy_entry_a(void) {}
static void dummy_entry_b(void) {}
static void dummy_entry_low(void) {}

static void advance_ticks(uint32_t n) {
    for (uint32_t i = 0; i < n; i++) {
        g_mock_ticks++;
        scheduler_tick();
    }
}

int main(void) {
    printf("[TEST] Process Manager & Scheduler starting...\n");

    assert(mem_init((uintptr_t)fake_ram, sizeof(fake_ram)) == 0);
    scheduler_init(3, 5); /* quantum = 3 ticks, aging_threshold = 5 ticks */
    process_init();

    /* 1. Null process exists at PID 0 */
    assert(process_get_pid() == 0);
    assert(strcmp(process_get_name(0), "null") == 0);
    assert(process_get_state(0) == PROC_CURRENT);

    /* 2. Create two equal-priority processes (prio 5) + heap allocations */
    int32_t p1 = process_create("worker1", dummy_entry_a, 5, 4096);
    int32_t p2 = process_create("worker2", dummy_entry_b, 5, 4096);
    assert(p1 > 0 && p2 > 0 && p1 != p2);
    assert(process_get_state(p1) == PROC_READY);
    assert(process_get_state(p2) == PROC_READY);
    assert(process_alloc_heap(p1, 256) != NULL);
    assert(process_alloc_heap(p2, 512) != NULL);

    /* Yield from null -> should pick p1 (highest priority READY) */
    scheduler_yield();
    assert(process_get_pid() == p1);
    assert(process_get_state(p1) == PROC_CURRENT);
    assert(process_get_state(0) == PROC_READY);

    /* 3. Configurable Time Quantum (3 ticks): p1 runs 3 ticks, then RR switches to p2 */
    advance_ticks(2);
    assert(process_get_pid() == p1);
    advance_ticks(1); /* 3rd tick -> quantum expired -> switch to p2 */
    assert(process_get_pid() == p2);
    assert(process_get_state(p2) == PROC_CURRENT);
    assert(process_get_state(p1) == PROC_READY);

    /* 4. Reconfigure quantum to 2 ticks and verify */
    assert(scheduler_set_quantum(2) == 0);
    assert(scheduler_get_quantum() == 2);
    advance_ticks(1);
    assert(process_get_pid() == p2);
    advance_ticks(1);
    assert(process_get_pid() == p1);

    /* 5. Aging test: create low-priority process (prio 2) while p1 & p2 (prio 5) alternate */
    int32_t p_low = process_create("low_task", dummy_entry_low, 2, 4096);
    assert(p_low > 0);
    /* Run enough ticks for p_low to wait and age from priority 2 -> 6 (>5) */
    int low_ran = 0;
    for (int t = 0; t < 40; t++) {
        advance_ticks(1);
        if (process_get_pid() == p_low) {
            low_ran = 1;
            break;
        }
    }
    assert(low_ran == 1);
    scheduler_stats_t sstat;
    scheduler_get_stats(&sstat);
    assert(sstat.aging_boosts > 0);

    /* 6. Extra states: BLOCKED / SLEEPING + IPC send/receive */
    assert(process_set_state(p1, PROC_BLOCKED) == 0);
    assert(process_get_state(p1) == PROC_BLOCKED);
    assert(ipc_send(p1, 42, "hello-ipc") == 0);
    /* Sending unblocks p1 back to READY */
    assert(process_get_state(p1) == PROC_READY);
    assert(ipc_pending_count(p1) == 1);

    /* Switch to p1 and receive the IPC message */
    process_set_state(process_get_pid(), PROC_READY);
    process_set_current_pid(p1);
    process_set_state(p1, PROC_CURRENT);
    ipc_msg_t msg;
    assert(ipc_try_receive(&msg) == 0);
    assert(msg.value == 42);
    assert(strcmp(msg.text, "hello-ipc") == 0);

    /* 7. Termination and automatic memory cleanup */
    mem_stats_t m_before, m_after;
    mem_get_stats(&m_before);
    assert(process_kill(p2) == 0);
    assert(process_kill(p_low) == 0);
    process_set_current_pid(0);
    process_set_state(0, PROC_CURRENT);
    assert(process_kill(p1) == 0);
    mem_get_stats(&m_after);

    assert(process_get_state(p1) == PROC_TERMINATED);
    assert(process_get_state(p2) == PROC_TERMINATED);
    assert(m_after.stack_used_pages == 0);
    assert(m_after.heap_used_blocks == 0);

    /* 8. Invalid state transition rejected */
    assert(process_set_state(p1, PROC_READY) == -1);

    printf("[PASS] Process Manager, Scheduler, Aging & IPC tests passed! (switches=%u, aging_boosts=%u)\n",
           sstat.context_switches, sstat.aging_boosts);
    return 0;
}
