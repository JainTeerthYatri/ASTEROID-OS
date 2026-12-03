#ifndef ASTEROID_SYSCALL_H
#define ASTEROID_SYSCALL_H

#include <stdint.h>
#include <stdbool.h>

typedef enum {
    ASTEROID_SYS_GETPID = 0,
    ASTEROID_SYS_TICKS = 1,
    ASTEROID_SYS_EXIT = 2,
    ASTEROID_SYS_WAITPID = 3,
    ASTEROID_SYS_WRITE = 4,\n    ASTEROID_SYS_READ = 5,\n    ASTEROID_SYS_LS = 6,\n    ASTEROID_SYS_CAT = 7,\n    ASTEROID_SYS_COUNT = 8
} asteroid_syscall_number_t;

void asteroid_syscall_init(void);
void asteroid_syscall_dispatch(void *interrupt_frame);
void asteroid_syscall_user_test_reset(void);
bool asteroid_syscall_user_test_passed(void);
int32_t asteroid_syscall_user_test_exit_code(void);

#endif
