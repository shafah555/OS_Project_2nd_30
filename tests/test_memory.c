/* test_memory.c - Unit tests for Memory Manager */
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <stdint.h>
#include "memory.h"
#include "string.h"

static uint8_t fake_ram[1024 * 1024]; /* 1 MB simulated physical RAM */

int main(void) {
    printf("[TEST] Memory Manager starting...\n");

    /* 1. Initialization */
    assert(mem_init((uintptr_t)fake_ram, sizeof(fake_ram)) == 0);

    mem_stats_t st;
    mem_get_stats(&st);
    assert(st.total_managed_bytes > 0);
    assert(st.heap_free_blocks == 1);
    assert(st.heap_used_blocks == 0);
    assert(st.stack_total_pages >= 4);

    /* 2. Stack allocation & canary & deallocation */
    void* s1 = alloc_stack(4096);
    void* s2 = alloc_stack(8192);
    assert(s1 != NULL && s2 != NULL && s1 != s2);
    assert(stack_get_size(s1) == 4096);
    assert(stack_get_size(s2) == 8192);
    assert(stack_check_canary(s1) == true);
    assert(stack_check_canary(s2) == true);

    assert(free_stack(s1) == 0);
    assert(free_stack(s1) == -1); /* Double-free must fail */
    assert(free_stack((void*)((uint8_t*)s2 + 16)) == -1); /* Unaligned must fail */

    /* Reallocate s1 slot */
    void* s3 = alloc_stack(4096);
    assert(s3 == s1);
    assert(free_stack(s2) == 0);
    assert(free_stack(s3) == 0);

    /* 3. Heap allocation, Best-Fit, Splitting, and Coalescing */
    void* p1 = kmalloc(100);  /* aligned -> 112 */
    void* p2 = kmalloc(200);  /* aligned -> 208 */
    void* p3 = kmalloc(64);   /* aligned -> 64  */
    void* p4 = kmalloc(128);  /* aligned -> 128 */
    void* p5 = kmalloc(64);   /* barrier so p4 does not coalesce with tail */
    assert(p1 && p2 && p3 && p4 && p5);
    assert(((uintptr_t)p1 & 15U) == 0);
    assert(((uintptr_t)p2 & 15U) == 0);

    /* Free p2 (208B) and p4 (128B), leaving p1, p3, p5 allocated */
    assert(kfree(p2) == 0);
    assert(kfree(p4) == 0);

    /* Best-Fit test: allocating 120B (aligned 128B) should pick p4's 128B slot, NOT p2's 208B slot! */
    void* p_best = kmalloc(120);
    assert(p_best == p4);

    /* Coalesce test: free p1, p3, p_best, p5 -> all blocks coalesce back into 1 free block! */
    assert(kfree(p1) == 0);
    assert(kfree(p3) == 0);
    assert(kfree(p_best) == 0);
    assert(kfree(p5) == 0);

    mem_get_stats(&st);
    assert(st.heap_used_blocks == 0);
    assert(st.heap_free_blocks == 1);
    assert(st.heap_coalesce_count >= 3);

    /* 4. kcalloc & krealloc & double-free protection */
    uint8_t* z = (uint8_t*)kcalloc(10, 16);
    assert(z != NULL);
    for (int i = 0; i < 160; i++) {
        assert(z[i] == 0);
        z[i] = (uint8_t)(i & 0xFF);
    }
    uint8_t* zr = (uint8_t*)krealloc(z, 320);
    assert(zr != NULL);
    for (int i = 0; i < 160; i++) {
        assert(zr[i] == (uint8_t)(i & 0xFF));
    }
    assert(kfree(zr) == 0);
    assert(kfree(zr) == -1); /* Double-free */

    mem_get_stats(&st);
    assert(st.heap_used_blocks == 0);
    assert(st.stack_used_pages == 0);

    printf("[PASS] Memory Manager tests passed! (coalesced=%u)\n", st.heap_coalesce_count);
    return 0;
}
