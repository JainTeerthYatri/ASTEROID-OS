#ifndef ASTEROID_SYSCALL_H
#define ASTEROID_SYSCALL_H
#include <stdint.h>
#include <stdbool.h>

#define ASTEROID_SYSCALL_WRITEFILE_MAX 4000U
typedef enum {
    ASTEROID_SYS_GETPID = 0,
    ASTEROID_SYS_TICKS = 1,
    ASTEROID_SYS_EXIT = 2,
    ASTEROID_SYS_WAITPID = 3,
    ASTEROID_SYS_WRITE = 4,
    ASTEROID_SYS_READ = 5,
    ASTEROID_SYS_LS = 6,
    ASTEROID_SYS_CAT = 7,
    ASTEROID_SYS_WRITEFILE = 8,
    ASTEROID_SYS_DELETEFILE = 9,
    ASTEROID_SYS_UDP_BIND = 10,
    ASTEROID_SYS_UDP_SEND = 11,
    ASTEROID_SYS_UDP_RECV = 12,
    ASTEROID_SYS_UDP_UNBIND = 13,
    ASTEROID_SYS_TCP_LISTEN = 14,
    ASTEROID_SYS_TCP_UNLISTEN = 15,
    ASTEROID_SYS_TCP_ACCEPT = 16,
    ASTEROID_SYS_TCP_SEND = 17,
    ASTEROID_SYS_TCP_RECV = 18,
    ASTEROID_SYS_TCP_CLOSE = 19,
    ASTEROID_SYS_TCP_CONNECT = 20,
    ASTEROID_SYS_TCP_STATUS = 21,
    ASTEROID_SYS_TCP_WAIT = 22,
    ASTEROID_SYS_RANDOM_BYTES = 23,
    ASTEROID_SYS_COUNT = 24
} asteroid_syscall_number_t;
void asteroid_syscall_init(void);
void asteroid_syscall_dispatch(void *interrupt_frame);
void asteroid_syscall_user_test_reset(void);
bool asteroid_syscall_user_test_passed(void);
int32_t asteroid_syscall_user_test_exit_code(void);
#endif
