#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <asteroid/heap.h>
#include <asteroid/pmm.h>

#define ARENA_MAGIC 0x4153544152454E41ULL
#define BLOCK_MAGIC 0x415354424C4F434BULL
#define MIN_SPLIT_SIZE 16U

typedef struct heap_block heap_block_t;
typedef struct heap_arena heap_arena_t;

struct heap_block {
    size_t size;
    heap_block_t *previous;
    heap_block_t *next;
    heap_arena_t *arena;
    uint64_t magic;
    bool free;
} __attribute__((aligned(ASTEROID_HEAP_ALIGNMENT)));

struct heap_arena {
    heap_arena_t *next;
    heap_block_t *first;
    uint64_t magic;
};

static heap_arena_t *arena_list;
static size_t arena_count;
static size_t free_bytes;
static bool heap_ready;

static size_t align_up(size_t value) {
    if (value > SIZE_MAX - (ASTEROID_HEAP_ALIGNMENT - 1U)) {
        return 0;
    }
    return (value + ASTEROID_HEAP_ALIGNMENT - 1U) &
           ~(size_t)(ASTEROID_HEAP_ALIGNMENT - 1U);
}

static size_t arena_header_size(void) {
    return align_up(sizeof(heap_arena_t));
}

static size_t block_header_size(void) {
    return align_up(sizeof(heap_block_t));
}

static heap_arena_t *create_arena(void) {
    uint8_t *memory = (uint8_t *)asteroid_pmm_alloc_page();
    if (memory == NULL) {
        return NULL;
    }

    heap_arena_t *arena = (heap_arena_t *)memory;
    arena->next = arena_list;
    arena->magic = ARENA_MAGIC;

    size_t offset = arena_header_size();
    if (offset == 0 || offset + block_header_size() >= ASTEROID_HEAP_PAGE_SIZE) {
        (void)asteroid_pmm_free_page(memory);
        return NULL;
    }

    heap_block_t *block = (heap_block_t *)(memory + offset);
    block->size = ASTEROID_HEAP_PAGE_SIZE - offset - block_header_size();
    block->previous = NULL;
    block->next = NULL;
    block->arena = arena;
    block->magic = BLOCK_MAGIC;
    block->free = true;

    arena->first = block;
    arena_list = arena;
    arena_count++;
    free_bytes += block->size;
    return arena;
}

bool asteroid_heap_init(void) {
    if (heap_ready) {
        return false;
    }
    if (create_arena() == NULL) {
        return false;
    }
    heap_ready = true;
    return true;
}

void *asteroid_kmalloc(size_t requested_size) {
    if (!heap_ready || requested_size == 0) {
        return NULL;
    }

    size_t size = align_up(requested_size);
    if (size == 0 || size > ASTEROID_HEAP_PAGE_SIZE -
                               arena_header_size() - block_header_size()) {
        return NULL;
    }

    for (;;) {
        for (heap_arena_t *arena = arena_list; arena != NULL; arena = arena->next) {
            if (arena->magic != ARENA_MAGIC) {
                return NULL;
            }

            for (heap_block_t *block = arena->first; block != NULL; block = block->next) {
                if (block->magic != BLOCK_MAGIC || block->arena != arena) {
                    return NULL;
                }
                if (!block->free || block->size < size) {
                    continue;
                }

                size_t remainder = block->size - size;
                bool did_split = false;
                if (remainder >= block_header_size() + MIN_SPLIT_SIZE) {
                    did_split = true;
                    uint8_t *payload = (uint8_t *)block + block_header_size();
                    heap_block_t *split = (heap_block_t *)(payload + size);
                    split->size = remainder - block_header_size();
                    split->previous = block;
                    split->next = block->next;
                    split->arena = arena;
                    split->magic = BLOCK_MAGIC;
                    split->free = true;

                    if (split->next != NULL) {
                        split->next->previous = split;
                    }
                    block->next = split;
                    block->size = size;
                }

                block->free = false;
                free_bytes -= block->size + (did_split ? block_header_size() : 0);
                return (uint8_t *)block + block_header_size();
            }
        }

        if (create_arena() == NULL) {
            return NULL;
        }
    }
}

static void merge_with_next(heap_block_t *block) {
    heap_block_t *next = block->next;
    if (next == NULL || !next->free || next->magic != BLOCK_MAGIC ||
        next->arena != block->arena) {
        return;
    }

    block->size += block_header_size() + next->size;
    free_bytes += block_header_size();
    block->next = next->next;
    if (block->next != NULL) {
        block->next->previous = block;
    }
    next->magic = 0;
}

bool asteroid_kfree(void *pointer) {
    if (!heap_ready || pointer == NULL) {
        return false;
    }

    uintptr_t address = (uintptr_t)pointer;
    if ((address & (ASTEROID_HEAP_ALIGNMENT - 1U)) != 0) {
        return false;
    }

    heap_block_t *block = NULL;
    heap_arena_t *arena = NULL;

    for (heap_arena_t *candidate = arena_list; candidate != NULL;
         candidate = candidate->next) {
        if (candidate->magic != ARENA_MAGIC) {
            return false;
        }
        for (heap_block_t *current = candidate->first; current != NULL;
             current = current->next) {
            if (current->magic != BLOCK_MAGIC || current->arena != candidate) {
                return false;
            }
            if ((uint8_t *)current + block_header_size() == (uint8_t *)pointer) {
                block = current;
                arena = candidate;
                break;
            }
        }
        if (block != NULL) {
            break;
        }
    }

    if (block == NULL || block->free) {
        return false;
    }
    block->free = true;
    free_bytes += block->size;

    merge_with_next(block);
    if (block->previous != NULL && block->previous->free) {
        block = block->previous;
        merge_with_next(block);
    }

    if (block->previous == NULL && block->next == NULL && arena_count > 1) {
        heap_arena_t **link = &arena_list;
        while (*link != NULL && *link != arena) {
            link = &(*link)->next;
        }

        if (*link == arena) {
            *link = arena->next;
            arena_count--;
            free_bytes -= block->size;
            arena->magic = 0;
            return asteroid_pmm_free_page(arena);
        }
    }

    return true;
}

size_t asteroid_heap_free_bytes(void) {
    return heap_ready ? free_bytes : 0;
}

size_t asteroid_heap_arena_count(void) {
    return heap_ready ? arena_count : 0;
}
