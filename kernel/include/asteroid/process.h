#ifndef ASTEROID_PROCESS_H
#define ASTEROID_PROCESS_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <asteroid/scheduler.h>
#define ASTEROID_PROCESS_MAX ASTEROID_SCHEDULER_MAX_TASKS
#define ASTEROID_PROCESS_NAME_MAX 24U
#define ASTEROID_PROCESS_KERNEL_STACK_SIZE 4096U
typedef uint32_t asteroid_pid_t;
typedef void (*asteroid_process_entry_t)(void *argument);
typedef enum { ASTEROID_PROCESS_UNUSED=0, ASTEROID_PROCESS_READY, ASTEROID_PROCESS_RUNNING, ASTEROID_PROCESS_EXITED } asteroid_process_state_t;
/* Explicit per-process privileges; newly created user processes get none. */
typedef uint32_t asteroid_capability_mask_t;
enum {
    ASTEROID_CAP_CONSOLE_WRITE = 1U << 0,
    ASTEROID_CAP_CONSOLE_READ = 1U << 1,
    ASTEROID_CAP_FILESYSTEM_READ = 1U << 2,
    ASTEROID_CAP_FILESYSTEM_WRITE = 1U << 3,
    ASTEROID_CAP_FILESYSTEM_DELETE = 1U << 4,
    ASTEROID_CAP_PROCESS_WAIT = 1U << 5,
    ASTEROID_CAP_NETWORK_BIND = 1U << 6,
    ASTEROID_CAP_NETWORK_SEND = 1U << 7,
    ASTEROID_CAP_NETWORK_RECEIVE = 1U << 8,
    ASTEROID_CAP_RANDOM = 1U << 9
};
#define ASTEROID_CAP_ALL ((asteroid_capability_mask_t)((1U << 10) - 1U))
typedef struct { asteroid_pid_t pid; asteroid_pid_t parent_pid; asteroid_process_state_t state; int32_t exit_code; char name[ASTEROID_PROCESS_NAME_MAX]; } asteroid_process_info_t;
bool asteroid_process_init(void);
/* Only the kernel bootstrap context (PID 1) can grant rights to READY tasks. */
bool asteroid_process_grant_capabilities(asteroid_pid_t pid,
                                         asteroid_capability_mask_t capabilities);
bool asteroid_process_has_capability(asteroid_pid_t pid,
                                     asteroid_capability_mask_t capability);
asteroid_pid_t asteroid_process_create(const char *name, asteroid_process_entry_t entry, void *argument);
asteroid_pid_t asteroid_process_create_user(const char *name, const void *code, size_t code_size);
asteroid_pid_t asteroid_process_create_elf(const char *name, const void *image, size_t image_size);
asteroid_pid_t asteroid_process_create_elf_from_vfs(const char *name, const char *path, const char *const argv[], const char *const envp[]);
asteroid_pid_t asteroid_process_create_elf_with_args(const char *name, const void *image, size_t image_size, const char *const argv[], const char *const envp[]);
asteroid_pid_t asteroid_process_current_pid(void);
bool asteroid_process_copy_from_user(void *destination, uintptr_t source, size_t length);
bool asteroid_process_user_buffer_writable(uintptr_t destination, size_t length);
bool asteroid_process_copy_to_user(uintptr_t destination, const void *source, size_t length);
uintptr_t asteroid_process_kernel_stack_top(asteroid_pid_t pid);
uint64_t asteroid_process_address_space_root(asteroid_pid_t pid);
bool asteroid_process_exit_current(int32_t exit_code);
uintptr_t *asteroid_process_user_return_rsp_slot(void);
uint32_t asteroid_process_count(void);
int32_t asteroid_process_wait(asteroid_pid_t pid, int32_t *exit_code);
bool asteroid_process_reap(asteroid_pid_t pid);
bool asteroid_process_get_info(asteroid_pid_t pid, asteroid_process_info_t *out_info);
#endif
