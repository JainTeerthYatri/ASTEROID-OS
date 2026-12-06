#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <asteroid/process.h>
#include <asteroid/heap.h>
#include <asteroid/scheduler.h>
#include <asteroid/address_space.h>
#include <asteroid/pmm.h>
#include <asteroid/vmm.h>
#include <asteroid/arch.h>
#include <asteroid/elf.h>
#include <asteroid/vfs.h>
#include <asteroid/udp.h>
#include <asteroid/tcp_stack.h>

#define PROCESS_STACK_GUARD_SIZE 64U
#define PROCESS_STACK_GUARD_BYTE 0xA5U

typedef struct {
    asteroid_process_info_t info;
    uint32_t scheduler_slot;
    asteroid_process_entry_t entry;
    void *argument;
    void *kernel_stack;
    uintptr_t kernel_stack_top;
    uintptr_t user_return_rsp;
    uintptr_t user_entry;
    uintptr_t user_stack_top;
    bool user_mode;
    asteroid_capability_mask_t capabilities;
    asteroid_address_space_t address_space;
} process_t;

static process_t processes[ASTEROID_PROCESS_MAX];
static uint32_t process_total;
static asteroid_pid_t next_pid;
static bool initialized;

static void initialize_process_kernel_stack(void *stack) {
    uint8_t *bytes = (uint8_t *)stack;
    for (size_t i = 0; i < ASTEROID_PROCESS_KERNEL_STACK_SIZE; i++) bytes[i] = 0;
    for (size_t i = 0; i < PROCESS_STACK_GUARD_SIZE; i++)
        bytes[i] = PROCESS_STACK_GUARD_BYTE;
}

static bool process_kernel_stack_guard_intact(const void *stack) {
    const uint8_t *bytes = (const uint8_t *)stack;
    if (stack == NULL) return false;
    for (size_t i = 0; i < PROCESS_STACK_GUARD_SIZE; i++)
        if (bytes[i] != PROCESS_STACK_GUARD_BYTE) return false;
    return true;
}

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

extern void asteroid_enter_user_mode(uintptr_t user_rip, uintptr_t user_rsp, uintptr_t *saved_kernel_rsp);

static void process_trampoline(void *argument) {
    process_t *process = (process_t *)argument;
    if (process == NULL || process->info.state != ASTEROID_PROCESS_READY) return;
    process->info.state = ASTEROID_PROCESS_RUNNING;
    process->info.exit_code = 0;
    if (process->user_mode) {
        asteroid_enter_user_mode(process->user_entry, process->user_stack_top,
                                 &process->user_return_rsp);
        /* A valid user process returns here only through ASTEROID_SYS_EXIT. */
        if (process->info.state != ASTEROID_PROCESS_EXITED) {
            process->info.exit_code = -1;
            process->info.state = ASTEROID_PROCESS_EXITED;
        }
    } else {
        if (process->entry != NULL) process->entry(process->argument);
        process->info.state = ASTEROID_PROCESS_EXITED;
    }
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
        processes[i].user_entry = 0;
        processes[i].user_stack_top = 0;
        processes[i].user_mode = false;
        processes[i].capabilities = 0U;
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

static void reset_process_record(process_t *process) {
    process->info.pid = 0;
    process->info.parent_pid = 0;
    process->info.state = ASTEROID_PROCESS_UNUSED;
    process->info.exit_code = 0;
    process->info.name[0] = '\0';
    process->scheduler_slot = UINT32_MAX;
    process->entry = NULL;
    process->argument = NULL;
    process->kernel_stack = NULL;
    process->kernel_stack_top = 0;
    process->user_return_rsp = 0;
    process->user_entry = 0;
    process->user_stack_top = 0;
    process->user_mode = false;
    process->capabilities = 0U;
    process->address_space.root = NULL;
    process->address_space.root_physical = 0;
    process->address_space.initialized = false;
}

static process_t *find_unused_process(void) {
    for (uint32_t i = 1; i < ASTEROID_PROCESS_MAX; i++)
        if (processes[i].info.state == ASTEROID_PROCESS_UNUSED) return &processes[i];
    return NULL;
}

static asteroid_pid_t create_process_internal(const char *name,
                                               asteroid_process_entry_t entry,
                                               void *argument,
                                               const void *user_code,
                                               size_t user_code_size) {
    if (!initialized || entry == NULL || next_pid == 0) return 0;
    if (user_code != NULL &&
        (user_code_size == 0 || user_code_size > ASTEROID_PAGE_SIZE)) return 0;

    process_t *process = find_unused_process();
    if (process == NULL) return 0;

    void *kernel_stack = asteroid_pmm_alloc_page();
    if (kernel_stack == NULL) return 0;
    initialize_process_kernel_stack(kernel_stack);
    if (!asteroid_address_space_create(&process->address_space)) {
        (void)asteroid_pmm_free_page(kernel_stack);
        return 0;
    }

    void *code_page = NULL;
    void *stack_page = NULL;
    bool code_mapped = false, stack_mapped = false;
    if (user_code != NULL) {
        code_page = asteroid_pmm_alloc_page();
        stack_page = asteroid_pmm_alloc_page();
        if (code_page == NULL || stack_page == NULL) goto user_setup_failed;

        if (!asteroid_address_space_map_allocated_page(
                &process->address_space, 0x00400000ULL, code_page,
                ASTEROID_VMM_USER)) goto user_setup_failed;
        code_mapped = true;
        if (!asteroid_address_space_map_allocated_page(
                &process->address_space, 0x00500000ULL, stack_page,
                ASTEROID_VMM_USER | ASTEROID_VMM_WRITABLE |
                ASTEROID_VMM_NO_EXECUTE)) goto user_setup_failed;
        stack_mapped = true;

        const uint8_t *source = (const uint8_t *)user_code;
        uint8_t *destination = (uint8_t *)code_page;
        for (size_t i = 0; i < user_code_size; i++) destination[i] = source[i];
    }

    process->info.pid = next_pid;
    process->info.parent_pid = asteroid_process_current_pid();
    process->info.state = ASTEROID_PROCESS_READY;
    process->info.exit_code = 0;
    copy_name(process->info.name, name);
    process->entry = entry;
    process->argument = argument;
    process->kernel_stack = kernel_stack;
    process->kernel_stack_top =
        ((uintptr_t)kernel_stack + ASTEROID_PROCESS_KERNEL_STACK_SIZE) &
        ~(uintptr_t)0xFULL;
    process->user_mode = user_code != NULL;
    process->capabilities = 0U;
    process->user_entry = user_code != NULL ? 0x00400000ULL : 0;
    process->user_stack_top = user_code != NULL ? 0x00501000ULL : 0;
    process->user_return_rsp = 0;

    int slot = asteroid_scheduler_create_configured(
        process_trampoline, process, process->kernel_stack_top,
        asteroid_address_space_root_physical(&process->address_space),
        &process->scheduler_slot);
    if (slot < 1) {
        (void)asteroid_address_space_destroy(&process->address_space, true);
        (void)asteroid_pmm_free_page(kernel_stack);
        reset_process_record(process);
        return 0;
    }

    next_pid++;
    process_total++;
    return process->info.pid;

user_setup_failed:
    if (code_mapped || stack_mapped) {
        (void)asteroid_address_space_destroy(&process->address_space, true);
        if (!code_mapped && code_page != NULL) (void)asteroid_pmm_free_page(code_page);
        if (!stack_mapped && stack_page != NULL) (void)asteroid_pmm_free_page(stack_page);
    } else {
        if (code_page != NULL) (void)asteroid_pmm_free_page(code_page);
        if (stack_page != NULL) (void)asteroid_pmm_free_page(stack_page);
        (void)asteroid_address_space_destroy(&process->address_space, true);
    }
    (void)asteroid_pmm_free_page(kernel_stack);
    reset_process_record(process);
    return 0;
}

asteroid_pid_t asteroid_process_create(const char *name,
                                       asteroid_process_entry_t entry,
                                       void *argument) {
    return create_process_internal(name, entry, argument, NULL, 0);
}

static void user_process_placeholder(void *argument) { (void)argument; }

asteroid_pid_t asteroid_process_create_user(const char *name,
                                            const void *code,
                                            size_t code_size) {
    if (code == NULL || code_size == 0 || code_size > ASTEROID_PAGE_SIZE)
        return 0;
    return create_process_internal(name, user_process_placeholder, NULL,
                                   code, code_size);
}

asteroid_pid_t asteroid_process_create_elf_with_args(const char *name,
                                           const void *image, size_t image_size,
                                           const char *const argv[],
                                           const char *const envp[]) {
    if (!initialized || image == NULL || image_size == 0 || next_pid == 0) return 0;
    process_t *process = find_unused_process();
    if (process == NULL) return 0;
    void *kernel_stack = asteroid_pmm_alloc_page();
    if (kernel_stack == NULL) return 0;
    initialize_process_kernel_stack(kernel_stack);
    if (!asteroid_address_space_create(&process->address_space)) {
        (void)asteroid_pmm_free_page(kernel_stack);
        return 0;
    }
    uintptr_t entry = 0, user_stack = 0;
    if (!asteroid_elf64_load_with_args(&process->address_space, image, image_size,
                                      argv, envp, &entry, &user_stack)) {
        (void)asteroid_address_space_destroy(&process->address_space, true);
        (void)asteroid_pmm_free_page(kernel_stack);
        reset_process_record(process);
        return 0;
    }
    /* Verify that syscall copy-out cannot modify RX executable pages,
       while the process's RW/NX stack remains a valid output buffer. */
    const uint8_t permission_probe = 0xA5U;
    uint8_t stack_original = 0U;
    uint64_t stack_probe = (uint64_t)user_stack &
                           ~((uint64_t)ASTEROID_PAGE_SIZE - 1U);
    if (asteroid_address_space_is_user_writable(&process->address_space, entry, 1U) ||
        !asteroid_address_space_is_user_writable(&process->address_space, stack_probe, 1U) ||
        asteroid_address_space_write_user(&process->address_space, entry,
                                          &permission_probe, 1U) ||
        !asteroid_address_space_read(&process->address_space, &stack_original,
                                     stack_probe, 1U) ||
        !asteroid_address_space_write_user(&process->address_space, stack_probe,
                                           &permission_probe, 1U) ||
        !asteroid_address_space_write(&process->address_space, stack_probe,
                                      &stack_original, 1U)) {
        (void)asteroid_address_space_destroy(&process->address_space, true);
        (void)asteroid_pmm_free_page(kernel_stack);
        reset_process_record(process);
        return 0;
    }
    asteroid_serial_write("ASTEROID OS: USER_WRITE_PERMISSION_GUARD_OK\r\n");
    process->info.pid = next_pid;
    process->info.parent_pid = asteroid_process_current_pid();
    process->info.state = ASTEROID_PROCESS_READY;
    process->info.exit_code = 0;
    copy_name(process->info.name, name);
    process->entry = user_process_placeholder;
    process->argument = NULL;
    process->kernel_stack = kernel_stack;
    process->kernel_stack_top = ((uintptr_t)kernel_stack +
        ASTEROID_PROCESS_KERNEL_STACK_SIZE) & ~(uintptr_t)0xFULL;
    process->user_mode = true;
    process->capabilities = 0U;
    process->user_entry = entry;
    process->user_stack_top = user_stack;
    process->user_return_rsp = 0;
    int slot = asteroid_scheduler_create_configured(process_trampoline, process,
        process->kernel_stack_top,
        asteroid_address_space_root_physical(&process->address_space),
        &process->scheduler_slot);
    if (slot < 1) {
        (void)asteroid_address_space_destroy(&process->address_space, true);
        (void)asteroid_pmm_free_page(kernel_stack);
        reset_process_record(process);
        return 0;
    }
    next_pid++;
    process_total++;
    return process->info.pid;
}

asteroid_pid_t asteroid_process_create_elf(const char *name,
                                           const void *image,
                                           size_t image_size) {
    return asteroid_process_create_elf_with_args(name, image, image_size, NULL, NULL);
}

asteroid_pid_t asteroid_process_create_elf_from_vfs(const char *name,
    const char *path, const char *const argv[], const char *const envp[]) {
    const void *image = NULL;
    size_t image_size = 0;
    if (!asteroid_vfs_open_executable(path, &image, &image_size)) return 0;
    asteroid_pid_t pid = asteroid_process_create_elf_with_args(
        name, image, image_size, argv, envp);
    return pid;
}

int32_t asteroid_process_wait(asteroid_pid_t pid, int32_t *exit_code) {
    if (!initialized || exit_code == NULL || pid <= 1U) return -10;
    process_t *process = find_by_pid(pid);
    asteroid_pid_t parent = asteroid_process_current_pid();
    if (process == NULL || process->info.parent_pid != parent) return -10;
    if (process->info.state != ASTEROID_PROCESS_EXITED) return -11;
    if (process->scheduler_slot == UINT32_MAX) {
        return -11;
    }
    if (!asteroid_scheduler_task_is_terminated(process->scheduler_slot)) {
        return -11;
    }
    *exit_code = process->info.exit_code;
    if (!asteroid_process_reap(pid)) return -11;
    return 0;
}

bool asteroid_process_exit_current(int32_t exit_code) {
    if (!initialized) return false;
    uint32_t slot = asteroid_scheduler_current_task_id();
    for (uint32_t i = 0; i < ASTEROID_PROCESS_MAX; i++) {
        process_t *process = &processes[i];
        /* Scheduler slots are reusable. Ignore exited process records so an
         * old PID cannot shadow the new process assigned to the same slot. */
        if ((process->info.state == ASTEROID_PROCESS_READY ||
             process->info.state == ASTEROID_PROCESS_RUNNING) &&
            process->scheduler_slot == slot) {
            uintptr_t *saved_rsp = &process->user_return_rsp;
            if (*saved_rsp == 0) return false;
            asteroid_udp_close_process(process->info.pid);
            asteroid_tcp_close_process(process->info.pid);
            process->info.exit_code = exit_code;
            process->info.state = ASTEROID_PROCESS_EXITED;
            return true;
        }
    }
    return false;
}

asteroid_pid_t asteroid_process_current_pid(void) {
    if (!initialized) return 0;
    uint32_t slot = asteroid_scheduler_current_task_id();
    for (uint32_t i = 0; i < ASTEROID_PROCESS_MAX; i++) {
        if ((processes[i].info.state == ASTEROID_PROCESS_READY ||
             processes[i].info.state == ASTEROID_PROCESS_RUNNING) &&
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
        if ((processes[i].info.state == ASTEROID_PROCESS_READY ||
             processes[i].info.state == ASTEROID_PROCESS_RUNNING) &&
            processes[i].scheduler_slot == slot) {
            return &processes[i].user_return_rsp;
        }
    }
    return NULL;
}

uint32_t asteroid_process_count(void) {
    return process_total;
}

bool asteroid_process_reap(asteroid_pid_t pid) {
    if (!initialized || pid <= 1U) return false;
    process_t *process = find_by_pid(pid);
    if (process == NULL || process->info.state != ASTEROID_PROCESS_EXITED ||
        process->scheduler_slot == UINT32_MAX ||
        !asteroid_scheduler_task_is_terminated(process->scheduler_slot)) {
        return false;
    }

    uint64_t root = asteroid_address_space_root_physical(&process->address_space);
    if (root == 0 || asteroid_scheduler_hardware_address_space_root() == root ||
        asteroid_scheduler_current_address_space_root() == root) {
        return false;
    }

    /* The scheduler has switched away from this task; its private CR3 and
       privilege-transition stack are no longer active on this CPU. */
    if (process->kernel_stack != NULL) {
        if (!process_kernel_stack_guard_intact(process->kernel_stack)) {
            asteroid_serial_write("ASTEROID OS: PROCESS_KERNEL_STACK_OVERFLOW_DETECTED\\r\\n");
            return false;
        }
        if (!asteroid_pmm_free_page(process->kernel_stack)) return false;
        process->kernel_stack = NULL;
    }
    if (!asteroid_address_space_destroy(&process->address_space, true)) {
        return false;
    }

    reset_process_record(process);
    if (process_total > 1U) process_total--;
    return true;
}

bool asteroid_process_grant_capabilities(asteroid_pid_t pid,
                                         asteroid_capability_mask_t capabilities) {
    if (!initialized || asteroid_process_current_pid() != 1U ||
        (capabilities & ~ASTEROID_CAP_ALL) != 0U)
        return false;
    process_t *process = find_by_pid(pid);
    if (process == NULL || !process->user_mode ||
        process->info.state != ASTEROID_PROCESS_READY)
        return false;
    process->capabilities |= capabilities;
    return true;
}

bool asteroid_process_has_capability(asteroid_pid_t pid,
                                     asteroid_capability_mask_t capability) {
    if (!initialized || capability == 0U ||
        (capability & (capability - 1U)) != 0U ||
        (capability & ~ASTEROID_CAP_ALL) != 0U)
        return false;
    process_t *process = find_by_pid(pid);
    return process != NULL && process->user_mode &&
           (process->info.state == ASTEROID_PROCESS_READY ||
            process->info.state == ASTEROID_PROCESS_RUNNING) &&
           (process->capabilities & capability) == capability;
}

bool asteroid_process_get_info(asteroid_pid_t pid,
                               asteroid_process_info_t *out_info) {
    /* This is a kernel-internal API, not a syscall. Kernel callers may use
       either high-half direct-map memory or valid low-half identity mappings
       (including the boot stack), so address-half heuristics are invalid. */
    if (!initialized || out_info == NULL) return false;
    process_t *process = find_by_pid(pid);
    if (process == NULL) return false;
    *out_info = process->info;
    return true;
}


bool asteroid_process_copy_from_user(void *destination, uintptr_t source, size_t length) {
    if (!initialized || destination == NULL || source >= 0x0000800000000000ULL ||
        length > 0x0000800000000000ULL - source) return false;
    uint32_t slot = asteroid_scheduler_current_task_id();
    for (uint32_t i = 0; i < ASTEROID_PROCESS_MAX; i++) {
        process_t *p = &processes[i];
        if (p->user_mode && p->scheduler_slot == slot &&
            (p->info.state == ASTEROID_PROCESS_RUNNING ||
             p->info.state == ASTEROID_PROCESS_READY))
            return asteroid_address_space_read(&p->address_space, destination, source, length);
    }
    return false;
}

bool asteroid_process_user_buffer_writable(uintptr_t destination, size_t length) {
    if (!initialized || destination >= 0x0000800000000000ULL ||
        length > 0x0000800000000000ULL - destination) return false;
    uint32_t slot = asteroid_scheduler_current_task_id();
    for (uint32_t i = 0; i < ASTEROID_PROCESS_MAX; i++) {
        process_t *p = &processes[i];
        if (p->user_mode && p->scheduler_slot == slot &&
            (p->info.state == ASTEROID_PROCESS_RUNNING ||
             p->info.state == ASTEROID_PROCESS_READY))
            return asteroid_address_space_is_user_writable(
                &p->address_space, destination, length);
    }
    return false;
}

bool asteroid_process_copy_to_user(uintptr_t destination, const void *source, size_t length) {
    if (!initialized || source == NULL || destination >= 0x0000800000000000ULL ||
        length > 0x0000800000000000ULL - destination) return false;
    uint32_t slot = asteroid_scheduler_current_task_id();
    for (uint32_t i = 0; i < ASTEROID_PROCESS_MAX; i++) {
        process_t *p = &processes[i];
        if (p->user_mode && p->scheduler_slot == slot &&
            (p->info.state == ASTEROID_PROCESS_RUNNING ||
             p->info.state == ASTEROID_PROCESS_READY))
            return asteroid_address_space_write_user(&p->address_space, destination, source, length);
    }
    return false;
}
