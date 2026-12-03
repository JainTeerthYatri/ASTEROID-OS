#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <asteroid/process.h>
#include <asteroid/heap.h>
#include <asteroid/scheduler.h>
#include <asteroid/address_space.h>

typedef struct {
    asteroid_process_info_t info;
    uint32_t scheduler_slot;
    asteroid_process_entry_t entry;
    void *argument;
    void *kernel_stack;
    uintptr_t kernel_stack_top;
    uintptr_t user_return_rsp;
    asteroid_address_space_t address_space;
} process_t;

static process_t processes[ASTEROID_PROCESS_MAX];
static uint32_t process_total;
static asteroid_pid_t next_pid;
static bool initialized;

static void copy_name(char *destination, const char *source) {
    uint32_t i = 0;
    if (source == NULL) source = "unnamed";
    while (i + 1U < ASTEROID_PROCESS_NAME_MAX && source[i] != '\0') {
        destination[i] = source[i];
        i++;
    }
    destination[i] = '\0';
}

static process_t *find_by_pid(asteroid_pid_t pid) {
    if (pid == 0) return NULL;
    for (uint32_t i = 0; i < ASTEROID_PROCESS_MAX; i++) {
        if (processes[i].info.state != ASTEROID_PROCESS_UNUSED &&
            processes[i].info.pid == pid) return &processes[i];
    }
    return NULL;
}

static void process_trampoline(void *argument) {
    process_t *process = (process_t *)argument;
    if (process == NULL || process->info.state != ASTEROID_PROCESS_READY) return;
    process->info.state = ASTEROID_PROCESS_RUNNING;
    process->info.exit_code = 0;
    if (process->entry != NULL) process->entry(process->argument);
    process->info.state = ASTEROID_PROCESS_EXITED;
}

bool asteroid_process_init(void) {
    if (initialized || !asteroid_scheduler_is_initialized()) return false;
    for (uint32_t i = 0; i < ASTEROID_PROCESS_MAX; i++) {
        processes[i].info.pid = 0;
        processes[i].info.parent_pid = 0;
        processes[i].info.state = ASTEROID_PROCESS_UNUSED;
        processes[i].info.exit_code = 0;
        processes[i].info.name[0] = '\0';
        processes[i].scheduler_slot = UINT32_MAX;
        processes[i].entry = NULL;
        processes[i].argument = NULL;
        processes[i].kernel_stack = NULL;
        processes[i].kernel_stack_top = 0;
        processes[i].user_return_rsp = 0;
        processes[i].address_space.root = NULL;
        processes[i].address_space.root_physical = 0;
        processes[i].address_space.initialized = false;
    }

    process_t *kernel = &processes[0];
    kernel->info.pid = 1;
    kernel->info.parent_pid = 0;
    kernel->info.state = ASTEROID_PROCESS_RUNNING;
    copy_name(kernel->info.name, "asteroid-kernel");
    kernel->scheduler_slot = 0;
    process_total = 1;
    next_pid = 2;
    initialized = true;
    return true;
}

asteroid_pid_t asteroid_process_create(const char *name,
                                       asteroid_process_entry_t entry,
                                       void *argument) {
    if (!initialized || entry == NULL || next_pid == 0) return 0;

    process_t *process = NULL;
    for (uint32_t i = 1; i < ASTEROID_PROCESS_MAX; i++) {
        if (processes[i].info.state == ASTEROID_PROCESS_UNUSED) {
            process = &processes[i];
            break;
        }
    }
    if (process == NULL) return 0;

    void *kernel_stack = asteroid_kmalloc(ASTEROID_PROCESS_KERNEL_STACK_SIZE);
    if (kernel_stack == NULL) return 0;

    process->address_space.root = NULL;
    process->address_space.root_physical = 0;
    process->address_space.initialized = false;
    if (!asteroid_address_space_create(&process->address_space)) {
        (void)asteroid_kfree(kernel_stack);
        return 0;
    }

    uintptr_t kernel_stack_top =
        ((uintptr_t)kernel_stack + ASTEROID_PROCESS_KERNEL_STACK_SIZE) & ~(uintptr_t)0xFULL;
    int slot = asteroid_scheduler_create(process_trampoline, process);
    if (slot < 1) {
        (void)asteroid_address_space_destroy(&process->address_space, true);
        (void)asteroid_kfree(kernel_stack);
        return 0;
    }
    if (!asteroid_scheduler_set_kernel_stack((uint32_t)slot, kernel_stack_top) ||
        !asteroid_scheduler_set_address_space((uint32_t)slot,
            asteroid_address_space_root_physical(&process->address_space))) {
        (void)asteroid_address_space_destroy(&process->address_space, true);
        (void)asteroid_kfree(kernel_stack);
        return 0;
    }

    process->info.pid = next_pid++;
    process->info.parent_pid = asteroid_process_current_pid();
    process->info.state = ASTEROID_PROCESS_READY;
    process->info.exit_code = 0;
    copy_name(process->info.name, name);
    process->scheduler_slot = (uint32_t)slot;
    process->entry = entry;
    process->argument = argument;
    process->kernel_stack = kernel_stack;
    process->kernel_stack_top = kernel_stack_top;
    process_total++;
    return process->info.pid;
}

asteroid_pid_t asteroid_process_current_pid(void) {
    if (!initialized) return 0;
    uint32_t slot = asteroid_scheduler_current_task_id();
    for (uint32_t i = 0; i < ASTEROID_PROCESS_MAX; i++) {
        if (processes[i].info.state != ASTEROID_PROCESS_UNUSED &&
            processes[i].scheduler_slot == slot) return processes[i].info.pid;
    }
    return 0;
}

uintptr_t asteroid_process_kernel_stack_top(asteroid_pid_t pid) {
    process_t *process = find_by_pid(pid);
    return process == NULL ? 0 : process->kernel_stack_top;
}

uint64_t asteroid_process_address_space_root(asteroid_pid_t pid) {
    process_t *process = find_by_pid(pid);
    return process == NULL ? 0 :
        asteroid_address_space_root_physical(&process->address_space);
}

uintptr_t *asteroid_process_user_return_rsp_slot(void) {
    if (!initialized) return NULL;
    uint32_t slot = asteroid_scheduler_current_task_id();
    for (uint32_t i = 0; i < ASTEROID_PROCESS_MAX; i++) {
        if (processes[i].info.state != ASTEROID_PROCESS_UNUSED &&
            processes[i].scheduler_slot == slot) {
            return &processes[i].user_return_rsp;
        }
    }
    return NULL;
}

uint32_t asteroid_process_count(void) {
    return process_total;
}

bool asteroid_process_get_info(asteroid_pid_t pid,
                               asteroid_process_info_t *out_info) {
    if (!initialized || out_info == NULL) return false;
    process_t *process = find_by_pid(pid);
    if (process == NULL) return false;
    *out_info = process->info;
    return true;
}
