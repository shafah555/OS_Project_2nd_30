/* memory.c - Optimized Memory Manager (Stack & Heap) */
#include "memory.h"
#include "io.h"
#include "string.h"
#include "serial.h"

#define MEM_MAGIC 0x4B4D454DU /* "KMEM" */
#define ALIGN16(x) (((x) + 15U) & ~(uintptr_t)15U)
#define ALIGN_PAGE(x) (((x) + (PAGE_SIZE - 1U)) & ~(uintptr_t)(PAGE_SIZE - 1U))
#define MIN_SPLIT_PAYLOAD 16U

typedef struct mem_block {
    uint32_t magic;
    size_t size;              /* Usable payload bytes */
    uint8_t is_free;
    uint8_t reserved[3];
    struct mem_block* prev;
    struct mem_block* next;
} mem_block_t;

#define BLOCK_HDR_SIZE ALIGN16(sizeof(mem_block_t))

/* Manager state */
static uint8_t mem_initialized = 0;
static uintptr_t g_pool_start = 0;
static size_t g_pool_size = 0;

/* Stack pool state */
static uintptr_t g_stack_start = 0;
static uint32_t g_stack_pages = 0;
static uint8_t  g_stack_bitmap[MAX_STACK_PAGES];
static uint16_t g_stack_alloc_len[MAX_STACK_PAGES];
static uint32_t g_stack_alloc_cnt = 0;
static uint32_t g_stack_free_cnt = 0;

/* Heap pool state */
static uintptr_t g_heap_start = 0;
static uintptr_t g_heap_end = 0;
static mem_block_t* g_heap_head = NULL;
static uint32_t g_heap_alloc_cnt = 0;
static uint32_t g_heap_free_cnt = 0;
static uint32_t g_heap_coalesce_cnt = 0;

int32_t mem_init(uintptr_t pool_start, size_t pool_size) {
    uint32_t flags = irq_save();

    uintptr_t aligned_start = ALIGN_PAGE(pool_start);
    if (aligned_start >= pool_start + pool_size) {
        irq_restore(flags);
        return -1;
    }

    size_t usable_size = (pool_start + pool_size) - aligned_start;
    usable_size &= ~(size_t)(PAGE_SIZE - 1U);

    /* Require at least 8 pages (32 KB) to partition stack + heap */
    if (usable_size < 8U * PAGE_SIZE) {
        irq_restore(flags);
        return -1;
    }

    uint32_t total_pages = (uint32_t)(usable_size / PAGE_SIZE);
    /* Reserve up to 128 pages (512 KB) or 25% of pool for stacks */
    uint32_t stack_pages = total_pages / 4U;
    if (stack_pages > 128U) {
        stack_pages = 128U;
    }
    if (stack_pages > MAX_STACK_PAGES) {
        stack_pages = MAX_STACK_PAGES;
    }
    if (stack_pages < 4U) {
        stack_pages = 4U;
    }

    g_pool_start = aligned_start;
    g_pool_size = usable_size;

    g_stack_start = aligned_start;
    g_stack_pages = stack_pages;
    memset(g_stack_bitmap, 0, sizeof(g_stack_bitmap));
    memset(g_stack_alloc_len, 0, sizeof(g_stack_alloc_len));
    g_stack_alloc_cnt = 0;
    g_stack_free_cnt = 0;

    g_heap_start = g_stack_start + (g_stack_pages * PAGE_SIZE);
    g_heap_end = aligned_start + usable_size;

    if (g_heap_end - g_heap_start <= BLOCK_HDR_SIZE + MIN_SPLIT_PAYLOAD) {
        irq_restore(flags);
        return -1;
    }

    g_heap_head = (mem_block_t*)g_heap_start;
    g_heap_head->magic = MEM_MAGIC;
    g_heap_head->size = (g_heap_end - g_heap_start) - BLOCK_HDR_SIZE;
    g_heap_head->is_free = 1;
    g_heap_head->reserved[0] = 0;
    g_heap_head->reserved[1] = 0;
    g_heap_head->reserved[2] = 0;
    g_heap_head->prev = NULL;
    g_heap_head->next = NULL;

    g_heap_alloc_cnt = 0;
    g_heap_free_cnt = 0;
    g_heap_coalesce_cnt = 0;
    mem_initialized = 1;

    irq_restore(flags);
    return 0;
}

void* kmalloc(size_t size) {
    if (!mem_initialized || size == 0) {
        return NULL;
    }

    uint32_t flags = irq_save();
    size_t req = ALIGN16(size);

    /* Best-Fit search: find smallest free block satisfying req */
    mem_block_t* best = NULL;
    mem_block_t* cur = g_heap_head;
    while (cur != NULL) {
        if (cur->magic != MEM_MAGIC) {
            irq_restore(flags);
            return NULL;
        }
        if (cur->is_free && cur->size >= req) {
            if (best == NULL || cur->size < best->size) {
                best = cur;
                if (best->size == req) {
                    break; /* Exact fit */
                }
            }
        }
        cur = cur->next;
    }

    if (best == NULL) {
        irq_restore(flags);
        return NULL;
    }

    /* Split block if remaining space holds another valid header + payload */
    if (best->size >= req + BLOCK_HDR_SIZE + MIN_SPLIT_PAYLOAD) {
        mem_block_t* rem = (mem_block_t*)((uint8_t*)best + BLOCK_HDR_SIZE + req);
        rem->magic = MEM_MAGIC;
        rem->size = best->size - req - BLOCK_HDR_SIZE;
        rem->is_free = 1;
        rem->reserved[0] = 0;
        rem->reserved[1] = 0;
        rem->reserved[2] = 0;
        rem->prev = best;
        rem->next = best->next;

        if (best->next != NULL) {
            best->next->prev = rem;
        }
        best->next = rem;
        best->size = req;
    }

    best->is_free = 0;
    g_heap_alloc_cnt++;

    void* ptr = (void*)((uint8_t*)best + BLOCK_HDR_SIZE);
    irq_restore(flags);
    return ptr;
}

void* kcalloc(size_t count, size_t size) {
    if (count == 0 || size == 0) {
        return NULL;
    }
    /* Overflow check for 32-bit multiplication */
    if (count > ((size_t)-1) / size) {
        return NULL;
    }
    size_t total = count * size;
    void* ptr = kmalloc(total);
    if (ptr != NULL) {
        memset(ptr, 0, total);
    }
    return ptr;
}

void* krealloc(void* ptr, size_t new_size) {
    if (ptr == NULL) {
        return kmalloc(new_size);
    }
    if (new_size == 0) {
        kfree(ptr);
        return NULL;
    }

    uintptr_t addr = (uintptr_t)ptr;
    if (!mem_initialized || addr < g_heap_start + BLOCK_HDR_SIZE || addr >= g_heap_end) {
        return NULL;
    }

    mem_block_t* block = (mem_block_t*)((uint8_t*)ptr - BLOCK_HDR_SIZE);
    if (block->magic != MEM_MAGIC || block->is_free) {
        return NULL;
    }

    size_t aligned_new = ALIGN16(new_size);
    if (block->size >= aligned_new) {
        return ptr;
    }

    void* new_ptr = kmalloc(new_size);
    if (new_ptr == NULL) {
        return NULL;
    }
    memcpy(new_ptr, ptr, block->size);
    kfree(ptr);
    return new_ptr;
}

int32_t kfree(void* ptr) {
    if (!mem_initialized || ptr == NULL) {
        return -1;
    }

    uintptr_t addr = (uintptr_t)ptr;
    if (addr < g_heap_start + BLOCK_HDR_SIZE || addr >= g_heap_end) {
        return -1;
    }

    uint32_t flags = irq_save();
    mem_block_t* block = (mem_block_t*)((uint8_t*)ptr - BLOCK_HDR_SIZE);

    if (block->magic != MEM_MAGIC || block->is_free) {
        irq_restore(flags);
        return -1;
    }

    block->is_free = 1;
    g_heap_free_cnt++;

    /* Coalesce with next block if free */
    if (block->next != NULL && block->next->magic == MEM_MAGIC && block->next->is_free) {
        mem_block_t* nxt = block->next;
        block->size += BLOCK_HDR_SIZE + nxt->size;
        block->next = nxt->next;
        if (nxt->next != NULL) {
            nxt->next->prev = block;
        }
        nxt->magic = 0;
        g_heap_coalesce_cnt++;
    }

    /* Coalesce with previous block if free */
    if (block->prev != NULL && block->prev->magic == MEM_MAGIC && block->prev->is_free) {
        mem_block_t* prv = block->prev;
        prv->size += BLOCK_HDR_SIZE + block->size;
        prv->next = block->next;
        if (block->next != NULL) {
            block->next->prev = prv;
        }
        block->magic = 0;
        g_heap_coalesce_cnt++;
    }

    irq_restore(flags);
    return 0;
}

void* alloc_stack(size_t size) {
    if (!mem_initialized) {
        return NULL;
    }
    if (size == 0) {
        size = DEFAULT_STACK_SIZE;
    }

    uint32_t pages_needed = (size + PAGE_SIZE - 1U) / PAGE_SIZE;
    if (pages_needed == 0 || pages_needed > g_stack_pages) {
        return NULL;
    }

    uint32_t flags = irq_save();
    uint32_t run = 0;
    uint32_t start_page = 0;
    uint8_t found = 0;

    for (uint32_t i = 0; i < g_stack_pages; i++) {
        if (g_stack_bitmap[i] == 0) {
            if (run == 0) {
                start_page = i;
            }
            run++;
            if (run == pages_needed) {
                found = 1;
                break;
            }
        } else {
            run = 0;
        }
    }

    if (!found) {
        irq_restore(flags);
        return NULL;
    }

    for (uint32_t i = start_page; i < start_page + pages_needed; i++) {
        g_stack_bitmap[i] = 1;
    }
    g_stack_alloc_len[start_page] = (uint16_t)pages_needed;
    g_stack_alloc_cnt++;

    void* base = (void*)(g_stack_start + start_page * PAGE_SIZE);
    memset(base, 0, pages_needed * PAGE_SIZE);
    *(uint32_t*)base = STACK_CANARY;

    irq_restore(flags);
    return base;
}

int32_t free_stack(void* stack_base) {
    if (!mem_initialized || stack_base == NULL) {
        return -1;
    }

    uintptr_t addr = (uintptr_t)stack_base;
    uintptr_t stack_end = g_stack_start + (g_stack_pages * PAGE_SIZE);
    if (addr < g_stack_start || addr >= stack_end) {
        return -1;
    }
    if (((addr - g_stack_start) % PAGE_SIZE) != 0) {
        return -1;
    }

    uint32_t flags = irq_save();
    uint32_t start_page = (uint32_t)((addr - g_stack_start) / PAGE_SIZE);
    uint16_t pages = g_stack_alloc_len[start_page];

    if (pages == 0 || start_page + pages > g_stack_pages) {
        irq_restore(flags);
        return -1;
    }

    for (uint32_t i = start_page; i < start_page + pages; i++) {
        g_stack_bitmap[i] = 0;
    }
    g_stack_alloc_len[start_page] = 0;
    g_stack_free_cnt++;

    irq_restore(flags);
    return 0;
}

size_t stack_get_size(void* stack_base) {
    if (!mem_initialized || stack_base == NULL) {
        return 0;
    }
    uintptr_t addr = (uintptr_t)stack_base;
    uintptr_t stack_end = g_stack_start + (g_stack_pages * PAGE_SIZE);
    if (addr < g_stack_start || addr >= stack_end || ((addr - g_stack_start) % PAGE_SIZE) != 0) {
        return 0;
    }
    uint32_t start_page = (uint32_t)((addr - g_stack_start) / PAGE_SIZE);
    return (size_t)g_stack_alloc_len[start_page] * PAGE_SIZE;
}

bool stack_check_canary(void* stack_base) {
    if (stack_get_size(stack_base) == 0) {
        return false;
    }
    return (*(uint32_t*)stack_base) == STACK_CANARY;
}

void mem_get_stats(mem_stats_t* stats) {
    if (stats == NULL) {
        return;
    }
    memset(stats, 0, sizeof(mem_stats_t));
    if (!mem_initialized) {
        return;
    }

    uint32_t flags = irq_save();

    stats->total_managed_bytes = (uint32_t)g_pool_size;
    stats->stack_total_pages = g_stack_pages;
    stats->stack_total_bytes = g_stack_pages * PAGE_SIZE;

    uint32_t used_pages = 0;
    for (uint32_t i = 0; i < g_stack_pages; i++) {
        if (g_stack_bitmap[i]) {
            used_pages++;
        }
    }
    stats->stack_used_pages = used_pages;
    stats->stack_used_bytes = used_pages * PAGE_SIZE;
    stats->stack_free_bytes = (g_stack_pages - used_pages) * PAGE_SIZE;
    stats->stack_alloc_count = g_stack_alloc_cnt;
    stats->stack_free_count = g_stack_free_cnt;

    stats->heap_total_bytes = (uint32_t)(g_heap_end - g_heap_start);
    stats->heap_alloc_count = g_heap_alloc_cnt;
    stats->heap_free_count = g_heap_free_cnt;
    stats->heap_coalesce_count = g_heap_coalesce_cnt;

    mem_block_t* cur = g_heap_head;
    while (cur != NULL && cur->magic == MEM_MAGIC) {
        if (cur->is_free) {
            stats->heap_free_blocks++;
            stats->heap_free_bytes += cur->size;
            if (cur->size > stats->heap_largest_free) {
                stats->heap_largest_free = cur->size;
            }
        } else {
            stats->heap_used_blocks++;
            stats->heap_used_bytes += cur->size;
        }
        cur = cur->next;
    }

    irq_restore(flags);
}

void mem_print_stats(void) {
    mem_stats_t st;
    mem_get_stats(&st);

    kprintf("\n--- Memory Manager Stats ---\n");
    kprintf("Total Managed : %u bytes\n", st.total_managed_bytes);
    kprintf("Stack Pool    : %u/%u pages (%u/%u bytes used, alloc=%u, free=%u)\n",
            st.stack_used_pages, st.stack_total_pages,
            st.stack_used_bytes, st.stack_total_bytes,
            st.stack_alloc_count, st.stack_free_count);
    kprintf("Heap Pool     : used=%u B (%u blks), free=%u B (%u blks), max_free=%u B\n",
            st.heap_used_bytes, st.heap_used_blocks,
            st.heap_free_bytes, st.heap_free_blocks,
            st.heap_largest_free);
    kprintf("Heap Ops      : alloc=%u, free=%u, coalesced=%u\n",
            st.heap_alloc_count, st.heap_free_count, st.heap_coalesce_count);
    kprintf("----------------------------\n");
}
