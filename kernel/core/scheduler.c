#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <asteroid/scheduler.h>

typedef enum {
    TASK_UNUSED = 0,
    TASK_READY,
    TASK_RUNNING,
    TASK_TERMINATED
} task_state_t;

typedef struct {
    struct asteroid_interrupt_frame *frame;
    asteroid_task_entry_t entry;
    void *argument;
    task_state_t state;
} task_t;

static task_t tasks[ASTEROID_SCHEDULER_MAX_TASKS];
static uint8_t task_stacks[ASTEROID_SCHEDULER_MAX_TASKS - 1U][ASTEROID_TASK_STACK_SIZE]
    __attribute__((aligned(16)));
static task_t *current_task;
static uint32_t task_count;
static uint32_t terminated_count;
static bool initialized;
static bool first_timer_logged;

extern void asteroid_serial_write(const char *text);

static void task_trampoline(void) {
    asteroid_serial_write("ASTEROID OS: PREEMPTIVE_TASK_STARTED\r\n");
    asteroid_task_entry_t entry = current_task->entry;
    void *argument = current_task->argument;
    if (entry != NULL) entry(argument);

    /* The next timer IRQ observes TERMINATED and schedules another task. */
    current_task->state = TASK_TERMINATED;
    for (;;) __asm__ volatile ("sti; hlt" : : : "memory");
}

bool asteroid_scheduler_init(void) {
    if (initialized) return false;
    for (uint32_t i = 0; i < ASTEROID_SCHEDULER_MAX_TASKS; i++) {
        tasks[i].frame = NULL;
        tasks[i].entry = NULL;
        tasks[i].argument = NULL;
        tasks[i].state = TASK_UNUSED;
    }
    /* Slot zero is the boot thread; its first interrupt saves its live frame. */
    tasks[0].state = TASK_RUNNING;
    current_task = &tasks[0];
    task_count = 1;
    terminated_count = 0;
    initialized = true;
    return true;
}

int asteroid_scheduler_create(asteroid_task_entry_t entry, void *argument) {
    if (!initialized || entry == NULL) return -1;

    for (uint32_t i = 1; i < ASTEROID_SCHEDULER_MAX_TASKS; i++) {
        if (tasks[i].state != TASK_UNUSED) continue;

        uintptr_t top = (uintptr_t)&task_stacks[i - 1U][ASTEROID_TASK_STACK_SIZE];
        top = (top & ~(uintptr_t)0xFULL) - 8ULL; /* SysV AMD64 function-entry stack alignment. */
        struct asteroid_interrupt_frame *frame =
            (struct asteroid_interrupt_frame *)(top - sizeof(*frame));

        uint64_t *words = (uint64_t *)frame;
        for (uint32_t word = 0; word < 20U; word++) words[word] = 0;
        frame->rip = (uint64_t)(uintptr_t)task_trampoline;
        frame->cs = 0x08U;
        frame->rflags = 0x202U; /* Reserved bit 1 and IF=1. */

        tasks[i].frame = frame;
        tasks[i].entry = entry;
        tasks[i].argument = argument;
        tasks[i].state = TASK_READY;
        task_count++;
        return (int)i;
    }
    return -1;
}

struct asteroid_interrupt_frame *asteroid_scheduler_on_timer(
    struct asteroid_interrupt_frame *frame) {
    if (!initialized || frame == NULL || current_task == NULL) return frame;
    if (!first_timer_logged) {
        first_timer_logged = true;
        asteroid_serial_write("ASTEROID OS: SCHEDULER_TIMER_IRQ_OK\r\n");
    }

    current_task->frame = frame;
    if (current_task->state == TASK_RUNNING) {
        current_task->state = TASK_READY;
    }

    uint32_t current_index = (uint32_t)(current_task - tasks);
    task_t *next = NULL;

    /* Round-robin through all ready tasks, including the boot thread. */
    for (uint32_t offset = 1; offset <= ASTEROID_SCHEDULER_MAX_TASKS; offset++) {
        uint32_t index = (current_index + offset) % ASTEROID_SCHEDULER_MAX_TASKS;
        if (tasks[index].state == TASK_READY && tasks[index].frame != NULL) {
            next = &tasks[index];
            break;
        }
    }

    if (next == NULL) {
        /* No other runnable task: continue the interrupted task. */
        current_task->state = TASK_RUNNING;
        return frame;
    }

    current_task = next;
    current_task->state = TASK_RUNNING;
    asteroid_serial_write("ASTEROID OS: PREEMPTIVE_FRAME_SELECTED\r\n");
    return current_task->frame;
}

uint32_t asteroid_scheduler_task_count(void) {
    return task_count;
}

uint32_t asteroid_scheduler_terminated_count(void) {
    uint32_t count = 0;
    for (uint32_t i = 1; i < ASTEROID_SCHEDULER_MAX_TASKS; i++) {
        if (tasks[i].state == TASK_TERMINATED) count++;
    }
    terminated_count = count;
    return terminated_count;
}
