/* process.h - Process Manager (PCB, States, Lifecycle, Utility Functions, and IPC) */
#ifndef PROCESS_H
#define PROCESS_H

#include "types.h"

#define MAX_PROCS        20
#define PROC_NAME_LEN    32
#define MIN_PRIORITY     0U
#define DEFAULT_PRIORITY 5U
#define MAX_PRIORITY     15U

#define IPC_QUEUE_SIZE   8
#define IPC_MAX_DATA     64

typedef enum proc_state {
    PROC_UNUSED = 0,
    PROC_READY,
    PROC_CURRENT,
    PROC_TERMINATED,
    PROC_BLOCKED,    /* Bonus state: waiting on IPC or event */
    PROC_SLEEPING    /* Bonus state: timed sleep */
} proc_state_t;

typedef struct ipc_msg {
    int32_t  sender_pid;
    uint32_t value;
    char     text[IPC_MAX_DATA];
} ipc_msg_t;

typedef void (*proc_entry_t)(void);

typedef struct pcb {
    int32_t      pid;
    char         name[PROC_NAME_LEN];
    proc_state_t state;

    uintptr_t    esp;
    void*        stack_base;
    size_t       stack_size;
    void*        heap_ptr;
    size_t       heap_size;

    proc_entry_t entry;

    uint32_t     base_priority;
    uint32_t     effective_priority;
    uint32_t     time_slice_rem;
    uint32_t     wait_ticks;
    uint32_t     cpu_ticks;
    uint32_t     sleep_ticks;
    uint32_t     created_at_tick;
    int32_t      exit_code;

    ipc_msg_t    ipc_queue[IPC_QUEUE_SIZE];
    uint8_t      ipc_head;
    uint8_t      ipc_tail;
    uint8_t      ipc_count;
} pcb_t;

/* Core Process Manager API */
void process_init(void);
int32_t process_create(const char* name, proc_entry_t entry, uint32_t priority, size_t stack_size);
int32_t process_set_state(int32_t pid, proc_state_t new_state);
void process_exit(int32_t exit_code);
int32_t process_kill(int32_t pid);
void process_reap_resources(void);
void process_sleep(uint32_t ticks);

/* Per-process heap convenience helpers */
void* process_alloc_heap(int32_t pid, size_t size);
void process_free_heap(int32_t pid);

/* Utility functions to query process-specific information */
pcb_t* process_get_pcb(int32_t pid);
pcb_t* process_get_current(void);
int32_t process_get_pid(void);
void process_set_current_pid(int32_t pid);
proc_state_t process_get_state(int32_t pid);
const char* process_get_name(int32_t pid);
uint32_t process_get_priority(int32_t pid);
const char* process_state_str(proc_state_t state);
uint32_t process_count_by_state(proc_state_t state);
void process_print_table(void);

/* Bonus: Inter-Process Communication (IPC) */
int32_t ipc_send(int32_t dest_pid, uint32_t value, const char* text);
int32_t ipc_receive(ipc_msg_t* out_msg);
int32_t ipc_try_receive(ipc_msg_t* out_msg);
uint8_t ipc_pending_count(int32_t pid);

#endif
