#ifndef ASTEROID_SYSCALL_H
#define ASTEROID_SYSCALL_H

#include <stdint.h>
#include <stdbool.h>

typedef enum {
    ASTEROID_SYS_GETPID = 0,
    ASTEROID_SYS_TICKS = 1,
    ASTEROID_SYS_EXIT = 2,
    ASTEROID_SYS_COUNT = 3
} asteroid_syscall_number_t;

void asteroid_syscall_init(void);
void asteroid_syscall_dispatch(void *interrupt_frame);
bool asteroid_syscall_user_test_seen(void);
int64_t asteroid_syscall_user_test_exit_code(void);

#endif
