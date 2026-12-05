/* memory.h - Memory Manager (Stack & Heap allocation/deallocation, Best-Fit + Coalescing) */
#ifndef MEMORY_H
#define MEMORY_H

#include "types.h"

#define PAGE_SIZE          4096U
#define DEFAULT_STACK_SIZE 4096U
#define MAX_STACK_PAGES    256U
#define STACK_CANARY       0xDEADBEEFU

typedef struct mem_stats {
    uint32_t total_managed_bytes;

    /* Stack pool metrics */
    uint32_t stack_total_bytes;
    uint32_t stack_used_bytes;
    uint32_t stack_free_bytes;
    uint32_t stack_total_pages;
    uint32_t stack_used_pages;
    uint32_t stack_alloc_count;
    uint32_t stack_free_count;

    /* Heap pool metrics */
    uint32_t heap_total_bytes;
    uint32_t heap_used_bytes;
    uint32_t heap_free_bytes;
    uint32_t heap_used_blocks;
    uint32_t heap_free_blocks;
    uint32_t heap_largest_free;
    uint32_t heap_alloc_count;
    uint32_t heap_free_count;
    uint32_t heap_coalesce_count;
} mem_stats_t;

/* Initialize memory manager over [pool_start, pool_start + pool_size) */
int32_t mem_init(uintptr_t pool_start, size_t pool_size);

/* Heap allocation / deallocation (Best-Fit + Splitting + Coalescing) */
void* kmalloc(size_t size);
void* kcalloc(size_t count, size_t size);
void* krealloc(void* ptr, size_t new_size);
int32_t kfree(void* ptr);

/* Stack allocation / deallocation (Page-aligned bitmap allocator) */
void* alloc_stack(size_t size);
int32_t free_stack(void* stack_base);
size_t stack_get_size(void* stack_base);
bool stack_check_canary(void* stack_base);

/* Diagnostics */
void mem_get_stats(mem_stats_t* stats);
void mem_print_stats(void);

#endif
