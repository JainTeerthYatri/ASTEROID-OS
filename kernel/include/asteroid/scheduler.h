#ifndef ASTEROID_SCHEDULER_H
#define ASTEROID_SCHEDULER_H

#include <stdbool.h>
#include <stdint.h>

typedef void (*asteroid_task_entry_t)(void *argument);

#define ASTEROID_SCHEDULER_MAX_TASKS 8U
#define ASTEROID_TASK_STACK_SIZE (16U * 1024U)

bool asteroid_scheduler_init(void);
bool asteroid_scheduler_is_initialized(void);
uint32_t asteroid_scheduler_current_task_id(void);
int asteroid_scheduler_create(asteroid_task_entry_t entry, void *argument);
int asteroid_scheduler_create_configured(asteroid_task_entry_t entry, void *argument,
                                         uintptr_t kernel_stack_top,
                                         uint64_t address_space_root,
                                         uint32_t *out_task_id);
bool asteroid_scheduler_task_is_terminated(uint32_t task_id);
bool asteroid_scheduler_release_task(uint32_t task_id);
bool asteroid_scheduler_set_kernel_stack(uint32_t task_id, uintptr_t stack_top);
bool asteroid_scheduler_set_address_space(uint32_t task_id, uint64_t root_physical);
uint64_t asteroid_scheduler_current_address_space_root(void);
uint64_t asteroid_scheduler_hardware_address_space_root(void);
uintptr_t asteroid_scheduler_current_kernel_stack_top(void);
void asteroid_scheduler_yield(void);
void asteroid_scheduler_on_timer(void);
/* Lifetime number of task slots successfully created; includes terminated tasks. */
uint32_t asteroid_scheduler_task_count(void);
/* Current runnable/running tasks, including the boot task. */
uint32_t asteroid_scheduler_active_count(void);
uint32_t asteroid_scheduler_terminated_count(void);

#endif
