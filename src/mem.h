#ifndef SASY_MEM_H
#define SASY_MEM_H

#include <stdint.h>
#include <stddef.h>

extern void *memset(void *d, int c, size_t n);

#define HEAP_MAGIC 0x53415359U
typedef struct mem_blk {
    size_t size;
    uint32_t free;
    uint32_t magic;
    struct mem_blk *next;
} mem_blk_t;

static mem_blk_t *heap_head = NULL;
static size_t heap_total_bytes = 0;

static void kheap_init(void *base, size_t bytes) {
    if (!base || bytes <= sizeof(mem_blk_t) + 64) return;
    heap_head = (mem_blk_t *)base;
    heap_head->size = bytes - sizeof(mem_blk_t);
    heap_head->free = 1;
    heap_head->magic = HEAP_MAGIC;
    heap_head->next = NULL;
    heap_total_bytes = bytes;
}

static void *kmalloc(size_t n) {
    if (!heap_head || n == 0) return NULL;
    size_t need = (n + 15U) & ~((size_t)15U);
    for (mem_blk_t *b = heap_head; b; b = b->next) {
        if (b->free && b->size >= need) {
            if (b->size >= need + sizeof(mem_blk_t) + 16U) {
                mem_blk_t *sp = (mem_blk_t *)((uint8_t *)(b + 1) + need);
                sp->size = b->size - need - sizeof(mem_blk_t);
                sp->free = 1;
                sp->magic = HEAP_MAGIC;
                sp->next = b->next;
                b->size = need;
                b->next = sp;
            }
            b->free = 0;
            return (void *)(b + 1);
        }
    }
    return NULL;
}

static inline void *kzalloc(size_t n) {
    void *p = kmalloc(n);
    if (p) memset(p, 0, n);
    return p;
}

static void kfree(void *ptr) {
    if (!ptr || !heap_head) return;
    mem_blk_t *b = ((mem_blk_t *)ptr) - 1;
    if (b->magic != HEAP_MAGIC) return;
    b->free = 1;
    /* Coalesce adjacent free blocks across heap */
    for (mem_blk_t *c = heap_head; c && c->next; ) {
        if (c->free && c->next->free) {
            c->size += sizeof(mem_blk_t) + c->next->size;
            c->next = c->next->next;
        } else c = c->next;
    }
}

static void kheap_stats(size_t *total, size_t *used, size_t *free_b, uint32_t *blocks) {
    size_t u = 0, f = 0; uint32_t n = 0;
    for (mem_blk_t *b = heap_head; b; b = b->next) {
        n++;
        if (b->free) f += b->size; else u += b->size;
    }
    if (total) *total = heap_total_bytes;
    if (used) *used = u;
    if (free_b) *free_b = f;
    if (blocks) *blocks = n;
}

#endif
