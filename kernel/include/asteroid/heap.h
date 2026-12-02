#ifndef ASTEROID_HEAP_H
#define ASTEROID_HEAP_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#define ASTEROID_HEAP_ALIGNMENT 16U
#define ASTEROID_HEAP_PAGE_SIZE 4096U

bool asteroid_heap_init(void);
void *asteroid_kmalloc(size_t size);
bool asteroid_kfree(void *pointer);
size_t asteroid_heap_free_bytes(void);
size_t asteroid_heap_arena_count(void);

#endif
