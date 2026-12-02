#ifndef ASTEROID_SYSCALL_H
#define ASTEROID_SYSCALL_H

#include <stdint.h>

typedef enum {
    ASTEROID_SYS_GETPID = 0,
    ASTEROID_SYS_TICKS = 1,
    ASTEROID_SYS_COUNT = 2
} asteroid_syscall_number_t;

void asteroid_syscall_init(void);
void asteroid_syscall_dispatch(void *interrupt_frame);

#endif
