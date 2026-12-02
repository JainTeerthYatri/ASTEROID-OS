#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <asteroid/scheduler.h>
#include <asteroid/arch.h>

typedef enum {
    TASK_UNUSED = 0,
    TASK_READY,
    TASK_RUNNING,
    TASK_TERMINATED
} task_state_t;

typedef struct {
    uintptr_t stack_pointer;
    uintptr_t kernel_stack_top;
    asteroid_task_entry_t entry;
    void *argument;
    task_state_t state;
} task_t;

static task_t tasks[ASTEROID_SCHEDULER_MAX_TASKS];
static uint8_t task_stacks[ASTEROID_SCHEDULER_MAX_TASKS - 1U][ASTEROID_TASK_STACK_SIZE]
    __attribute__((aligned(16)));
static task_t *current_task;
static uint32_t task_count;
static bool initialized;

extern void asteroid_context_switch(uintptr_t *old_stack_pointer,
                                    uintptr_t new_stack_pointer);
extern void asteroid_serial_write(const char *text);

static task_t *next_ready_task(void) {
    uint32_t current_index = (uint32_t)(current_task - tasks);
    for (uint32_t offset = 1; offset <= ASTEROID_SCHEDULER_MAX_TASKS; offset++) {
        uint32_t index = (current_index + offset) % ASTEROID_SCHEDULER_MAX_TASKS;
        if (tasks[index].state == TASK_READY) return &tasks[index];
    }
    return NULL;
}

static void task_exit(void) {
    current_task->state = TASK_TERMINATED;
    asteroid_scheduler_yield();
    for (;;) __asm__ volatile ("cli; hlt");
}

static void task_trampoline(void) {
    /* Interrupt gates clear IF; new tasks must re-enable timer preemption. */
    __asm__ volatile ("sti" : : : "memory");
    asteroid_serial_write("ASTEROID OS: PREEMPTIVE_TASK_STARTED\r\n");
    asteroid_task_entry_t entry = current_task->entry;
    void *argument = current_task->argument;
    if (entry != NULL) entry(argument);
    task_exit();
}

bool asteroid_scheduler_init(void) {
    if (initialized) return false;
    for (uint32_t i = 0; i < ASTEROID_SCHEDULER_MAX_TASKS; i++) {
        tasks[i].stack_pointer = 0;
        tasks[i].kernel_stack_top = 0;
        tasks[i].entry = NULL;
        tasks[i].argument = NULL;
        tasks[i].state = TASK_UNUSED;
    }
    /* Slot zero represents the boot thread and its live kernel stack. */
    tasks[0].state = TASK_RUNNING;
    tasks[0].kernel_stack_top = asteroid_tss_get_kernel_stack();
    current_task = &tasks[0];
    task_count = 1;
    initialized = true;
    return true;
}

int asteroid_scheduler_create(asteroid_task_entry_t entry, void *argument) {
    if (!initialized || entry == NULL) return -1;
    for (uint32_t i = 1; i < ASTEROID_SCHEDULER_MAX_TASKS; i++) {
        if (tasks[i].state != TASK_UNUSED && tasks[i].state != TASK_TERMINATED) continue;

        uintptr_t top = (uintptr_t)&task_stacks[i - 1U][ASTEROID_TASK_STACK_SIZE];
        top = (top & ~(uintptr_t)0xFULL) - sizeof(uintptr_t);
        uintptr_t *stack = (uintptr_t *)top;
        stack -= 7;

        /* Matches context.S: r15,r14,r13,r12,rbx,rbp,return address. */
        for (uint32_t reg = 0; reg < 6U; reg++) stack[reg] = 0;
        stack[6] = (uintptr_t)task_trampoline;

        tasks[i].stack_pointer = (uintptr_t)stack;
        tasks[i].kernel_stack_top = top;
        tasks[i].entry = entry;
        tasks[i].argument = argument;
        tasks[i].state = TASK_READY;
        task_count++;
        return (int)i;
    }
    return -1;
}

void asteroid_scheduler_yield(void) {
    if (!initialized || current_task == NULL) return;

    task_t *previous = current_task;
    if (previous->state == TASK_RUNNING) previous->state = TASK_READY;

    task_t *next = next_ready_task();
    if (next == NULL) {
        previous->state = TASK_RUNNING;
        return;
    }
    if (next == previous) {
        next->state = TASK_RUNNING;
        return;
    }

    next->state = TASK_RUNNING;
    current_task = next;
    asteroid_tss_set_kernel_stack(next->kernel_stack_top);
    asteroid_context_switch(&previous->stack_pointer, next->stack_pointer);
}

bool asteroid_scheduler_set_kernel_stack(uint32_t task_id, uintptr_t stack_top) {
    if (!initialized || task_id >= ASTEROID_SCHEDULER_MAX_TASKS ||
        stack_top == 0 || (stack_top & 0xFULL) != 0 ||
        tasks[task_id].state == TASK_UNUSED ||
        tasks[task_id].state == TASK_TERMINATED) return false;
    tasks[task_id].kernel_stack_top = stack_top;
    if (&tasks[task_id] == current_task) asteroid_tss_set_kernel_stack(stack_top);
    return true;
}

uintptr_t asteroid_scheduler_current_kernel_stack_top(void) {
    if (!initialized || current_task == NULL) return 0;
    return current_task->kernel_stack_top;
}

void asteroid_scheduler_on_timer(void) {
    asteroid_scheduler_yield();
}

uint32_t asteroid_scheduler_task_count(void) {
    return task_count;
}

uint32_t asteroid_scheduler_terminated_count(void) {
    uint32_t count = 0;
    for (uint32_t i = 1; i < ASTEROID_SCHEDULER_MAX_TASKS; i++) {
        if (tasks[i].state == TASK_TERMINATED) count++;
    }
    return count;
}

bool asteroid_scheduler_is_initialized(void) {
    return initialized;
}

uint32_t asteroid_scheduler_current_task_id(void) {
    if (!initialized || current_task == NULL) return UINT32_MAX;
    return (uint32_t)(current_task - tasks);
}
