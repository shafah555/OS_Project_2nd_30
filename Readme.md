# kacchiOS — CSE 3202 Operating Systems Sessional Project

A minimal, educational 32-bit x86 baremetal operating system extended with a **Memory Manager**, **Process Manager (with IPC & extended states)**, **Preemptive Priority Round-Robin Scheduler with Configurable Time Quantum & Aging**, and an interactive kernel shell.

---

## Implemented Checklist

### 1. Memory Manager (`memory.h`, `memory.c`)
- **Must Include:**
  - **Stack Allocation (`alloc_stack`)**: 4 KB page-aligned stack pool with bitmap tracking and `0xDEADBEEF` stack overflow canary.
  - **Heap Allocation (`kmalloc`, `kcalloc`, `krealloc`)**: 16-byte aligned dynamic heap allocator over memory beyond `__kernel_end`.
- **Good to Have:**
  - **Stack Deallocation (`free_stack`)**: Releases contiguous stack pages back to the pool with double-free and alignment validation.
  - **Heap Deallocation (`kfree`)**: Validates block magic (`0x4B4D454D`) and releases blocks safely.
- **Bonus:**
  - **Optimized Memory Allocation**: **Best-Fit** block selection, dynamic **block splitting**, and immediate **bi-directional coalescing** of adjacent free blocks, plus diagnostics (`mem_print_stats`).

### 2. Process Manager (`process.h`, `process.c`)
- **Must Include:**
  - **Process Table**: Static `pcb_t g_proc_table[MAX_PROCS]` (`MAX_PROCS = 20`) with PID `0` reserved for the `null` process.
  - **Process Creation (`process_create`)**: Allocates PCB slot, kernel stack via `alloc_stack()`, initializes x86 `ctx_switch` stack frame, and sets `PROC_READY`.
  - **State Transition (`process_set_state`)**: Validated transitions across states.
  - **Process Termination (`process_exit`, `process_kill`, `process_reap_resources`)**: Marks `PROC_TERMINATED` and frees heap & stack memory safely.
- **Good to Have:**
  - **Utility Functions**: `process_get_pcb`, `process_get_current`, `process_get_pid`, `process_get_state`, `process_get_name`, `process_get_priority`, `process_state_str`, `process_count_by_state`, `process_print_table`.
- **Bonus:**
  - **Additional States**: `PROC_UNUSED`, `PROC_BLOCKED`, and `PROC_SLEEPING` (with `process_sleep()`).
  - **Inter-Process Communication (IPC)**: Per-process bounded message mailbox (`ipc_send`, `ipc_receive`, `ipc_try_receive`, `ipc_pending_count`) with blocking receive (`PROC_BLOCKED`) and automatic wakeup (`PROC_READY`).

### 3. Scheduler & Interrupts (`scheduler.h`, `scheduler.c`, `context_switch.S`, `interrupts.h`, `interrupts.c`, `isr.S`)
- **Must Include:**
  - **Clear Scheduling Policy**: Priority-based Round-Robin scheduler (highest `effective_priority` `PROC_READY` process runs; equal-priority processes rotate in Round-Robin order).
  - **Context Switch (`ctx_switch`)**: 32-bit x86 assembly routine saving/restoring `EFLAGS`, `EBP`, `EBX`, `ESI`, `EDI`, and switching `ESP`.
  - **Hardware Timer Preemption**: GDT, IDT, 8259 PIC remapping (`0x20`/`0x28`), and 100 Hz PIT (`IRQ0`) driving `scheduler_tick()`.
- **Good to Have:**
  - **Configurable Time Quantum**: `scheduler_set_quantum(ticks)` / `scheduler_get_quantum()` and shell command `quantum <n>`.
- **Bonus:**
  - **Aging**: `PROC_READY` processes increment `wait_ticks` each tick; upon reaching `aging_threshold`, `effective_priority` increases (up to `MAX_PRIORITY`) to prevent starvation and resets to `base_priority` once scheduled.

---

## Build, Test, and Run (WSL2 Ubuntu + QEMU)

### Prerequisites
```bash
sudo apt-get update
sudo apt-get install -y build-essential gcc-multilib qemu-system-x86
```

### Build Kernel
```bash
make clean
make
```

### Run Code-Level Unit Tests
```bash
make test
```

### Boot in QEMU
```bash
make run
```
(Press `Ctrl+A` then `X` to exit QEMU.)

### Interactive Kernel Shell Commands (`kacchiOS> `)
- `help` — Show all commands
- `mem` / `memtest` — View memory stats and test stack/heap allocation, Best-Fit, and coalescing
- `ps` — Print process table (`PID`, `Name`, `State`, `Base/Eff Priority`, `Wait`, `CPU`, `Stack`, `Heap`)
- `sched` — View scheduler policy, quantum, ticks, context switches, and aging boosts
- `quantum <n>` / `aging <n>` — Configure time quantum and aging threshold dynamically
- `spawn <prio>` / `kill <pid>` — Spawn a sleeping background worker and terminate it
- `demo` — Run multi-process Round-Robin + Aging demonstration
- `ipc` — Run blocking `ipc_send` / `ipc_receive` demonstration
- `test` — Run full in-kernel self-test suite
