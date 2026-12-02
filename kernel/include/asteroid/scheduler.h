#ifndef ASTEROID_SCHEDULER_H
#define ASTEROID_SCHEDULER_H

#include <stdbool.h>
#include <stdint.h>

typedef void (*asteroid_task_entry_t)(void *argument);

#define ASTEROID_SCHEDULER_MAX_TASKS 8U
#define ASTEROID_TASK_STACK_SIZE (16U * 1024U)

struct asteroid_interrupt_frame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rsi, rdi, rbp, rdx, rcx, rbx, rax;
    uint64_t vector, error_code, rip, cs, rflags;
};

bool asteroid_scheduler_init(void);
int asteroid_scheduler_create(asteroid_task_entry_t entry, void *argument);
struct asteroid_interrupt_frame *asteroid_scheduler_on_timer(
    struct asteroid_interrupt_frame *frame);
uint32_t asteroid_scheduler_task_count(void);
uint32_t asteroid_scheduler_terminated_count(void);

#endif
