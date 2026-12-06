#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <asteroid/scheduler.h>
#include <asteroid/arch.h>

#define CR3_ADDRESS_MASK 0x000FFFFFFFFFF000ULL

typedef enum {
    TASK_UNUSED = 0,
    TASK_READY,
    TASK_RUNNING,
    TASK_TERMINATED
} task_state_t;

typedef struct {
    uintptr_t stack_pointer;
    uintptr_t kernel_stack_top;
    uint64_t address_space_root;
    asteroid_task_entry_t entry;
    void *argument;
    task_state_t state;
    uint8_t fpu_state[512] __attribute__((aligned(16)));
    bool fpu_state_initialized;
} task_t;

static task_t tasks[ASTEROID_SCHEDULER_MAX_TASKS];
static uint8_t task_stacks[ASTEROID_SCHEDULER_MAX_TASKS - 1U][ASTEROID_TASK_STACK_SIZE]
    __attribute__((aligned(16)));
static task_t *current_task;
static uint32_t task_count;
static bool initialized;
static uint64_t kernel_address_space_root;

static inline uint64_t read_cr3_root(void) {
    uint64_t value;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(value));
    return value & CR3_ADDRESS_MASK;
}

static inline void write_cr3_root(uint64_t root) {
    __asm__ volatile ("mov %0, %%cr3" : : "r"(root) : "memory");
}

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
        tasks[i].address_space_root = 0;
        tasks[i].entry = NULL;
        tasks[i].argument = NULL;
        tasks[i].state = TASK_UNUSED;
        tasks[i].fpu_state_initialized = false;
    }
    /* Slot zero represents the boot thread and its live kernel stack. */
    tasks[0].state = TASK_RUNNING;
    kernel_address_space_root = read_cr3_root();
    tasks[0].address_space_root = kernel_address_space_root;
    tasks[0].kernel_stack_top = asteroid_tss_get_kernel_stack();
    current_task = &tasks[0];
    task_count = 1;
    initialized = true;
    return true;
}

int asteroid_scheduler_create_configured(asteroid_task_entry_t entry, void *argument,
                                         uintptr_t kernel_stack_top,
                                         uint64_t address_space_root,
                                         uint32_t *out_task_id) {
    if (!initialized || entry == NULL || out_task_id == NULL || kernel_stack_top == 0 ||
        (kernel_stack_top & 0xFULL) != 0 || address_space_root == 0 ||
        (address_space_root & 0xFFFULL) != 0) return -1;
    for (uint32_t i = 1; i < ASTEROID_SCHEDULER_MAX_TASKS; i++) {
        if (tasks[i].state != TASK_UNUSED && tasks[i].state != TASK_TERMINATED) continue;

        uintptr_t top = (uintptr_t)&task_stacks[i - 1U][ASTEROID_TASK_STACK_SIZE];
        top = (top & ~(uintptr_t)0xFULL) - sizeof(uintptr_t);
        uintptr_t *stack = (uintptr_t *)top;
        stack -= 7;
        for (uint32_t reg = 0; reg < 6U; reg++) stack[reg] = 0;
        stack[6] = (uintptr_t)task_trampoline;

        /* Publish TASK_READY last: all execution context fields are now valid. */
        tasks[i].stack_pointer = (uintptr_t)stack;
        tasks[i].kernel_stack_top = kernel_stack_top;
        tasks[i].address_space_root = address_space_root;
        tasks[i].entry = entry;
        tasks[i].argument = argument;
        tasks[i].fpu_state_initialized = false;
        *out_task_id = i;
        tasks[i].state = TASK_READY;
        task_count++;
        return (int)i;
    }
    return -1;
}

int asteroid_scheduler_create(asteroid_task_entry_t entry, void *argument) {
    uintptr_t top = (uintptr_t)asteroid_tss_get_kernel_stack();
    uint32_t task_id;
    return asteroid_scheduler_create_configured(entry, argument, top,
                                                  kernel_address_space_root,
                                                  &task_id);
}

bool asteroid_scheduler_task_is_terminated(uint32_t task_id) {
    return initialized && task_id > 0 &&
           task_id < ASTEROID_SCHEDULER_MAX_TASKS &&
           tasks[task_id].state == TASK_TERMINATED;
}

bool asteroid_scheduler_release_task(uint32_t task_id) {
    if (!initialized || task_id == 0U ||
        task_id >= ASTEROID_SCHEDULER_MAX_TASKS) return false;
    task_t *task = &tasks[task_id];
    if (task == current_task || task->state != TASK_TERMINATED) return false;

    task->stack_pointer = 0U;
    task->kernel_stack_top = 0U;
    task->address_space_root = 0U;
    task->entry = NULL;
    task->argument = NULL;
    for (size_t i = 0; i < sizeof(task->fpu_state); ++i)
        task->fpu_state[i] = 0U;
    task->fpu_state_initialized = false;
    task->state = TASK_UNUSED;
    return true;
}

void asteroid_scheduler_yield(void) {
    if (!initialized || current_task == NULL) return;

    task_t *previous = current_task;
    task_state_t previous_state = previous->state;
    if (previous_state == TASK_RUNNING) previous->state = TASK_READY;

    task_t *next = next_ready_task();
    if (next == NULL) {
        /* A terminated task must never be resurrected just because the
           ready queue is empty. Restore RUNNING only for a task that was
           preempted while it was actually running. task_exit() will remain
           parked if no successor exists. */
        if (previous_state == TASK_RUNNING) previous->state = TASK_RUNNING;
        return;
    }
    if (next == previous) {
        next->state = TASK_RUNNING;
        return;
    }

    if (next->address_space_root == 0) {
        previous->state = TASK_RUNNING;
        return;
    }

    /* Kernel C code is built without SIMD/FPU instructions. Save the
       preempted task's complete x87/SSE state before restoring its successor. */
    __asm__ volatile ("fxsave64 %0" : "=m"(previous->fpu_state) : : "memory");
    previous->fpu_state_initialized = true;
    if (!next->fpu_state_initialized) {
        uint32_t initial_mxcsr = 0x1F80U;
        __asm__ volatile ("fninit");
        __asm__ volatile ("ldmxcsr %0" : : "m"(initial_mxcsr) : "memory");
        __asm__ volatile ("fxsave64 %0" : "=m"(next->fpu_state) : : "memory");
        next->fpu_state_initialized = true;
    }
    __asm__ volatile ("fxrstor64 %0" : : "m"(next->fpu_state) : "memory");

    if (read_cr3_root() != next->address_space_root)
        write_cr3_root(next->address_space_root);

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

bool asteroid_scheduler_set_address_space(uint32_t task_id, uint64_t root_physical) {
    if (!initialized || task_id >= ASTEROID_SCHEDULER_MAX_TASKS ||
        root_physical == 0 || (root_physical & 0xFFFULL) != 0 ||
        tasks[task_id].state == TASK_UNUSED ||
        tasks[task_id].state == TASK_TERMINATED) return false;
    tasks[task_id].address_space_root = root_physical;
    if (&tasks[task_id] == current_task && read_cr3_root() != root_physical)
        write_cr3_root(root_physical);
    return true;
}

uint64_t asteroid_scheduler_current_address_space_root(void) {
    if (!initialized || current_task == NULL) return 0;
    return current_task->address_space_root;
}

uint64_t asteroid_scheduler_hardware_address_space_root(void) {
    if (!initialized) return 0;
    return read_cr3_root();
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

uint32_t asteroid_scheduler_active_count(void) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < ASTEROID_SCHEDULER_MAX_TASKS; i++) {
        if (tasks[i].state == TASK_READY || tasks[i].state == TASK_RUNNING) count++;
    }
    return count;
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
