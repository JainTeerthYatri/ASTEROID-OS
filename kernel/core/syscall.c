#include <stdint.h>
#include <stdbool.h>
#include <asteroid/process.h>
#include <asteroid/timer.h>
#include <asteroid/syscall.h>
#include <asteroid/arch.h>

static bool user_test_seen;
static int64_t user_test_exit_code;

extern void asteroid_user_return_trampoline(void);

struct asteroid_interrupt_frame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rsi, rdi, rbp, rdx, rcx, rbx, rax;
    uint64_t vector, error_code, rip, cs, rflags;
};

void asteroid_syscall_dispatch(void *raw_frame) {
    struct asteroid_interrupt_frame *frame =
        (struct asteroid_interrupt_frame *)raw_frame;
    if (frame == 0) return;

    bool from_user = (frame->cs & 3U) == 3U;
    switch ((asteroid_syscall_number_t)frame->rax) {
        case ASTEROID_SYS_GETPID:
            frame->rax = asteroid_process_current_pid();
            if (from_user) user_test_seen = true;
            break;
        case ASTEROID_SYS_TICKS:
            frame->rax = asteroid_timer_ticks();
            if (from_user) user_test_seen = true;
            break;
        case ASTEROID_SYS_EXIT:
            if (!from_user) {
                frame->rax = (uint64_t)(int64_t)-1;
                break;
            }
            user_test_exit_code = (int64_t)frame->rdi;
            user_test_seen = true;
            frame->rip = (uint64_t)(uintptr_t)asteroid_user_return_trampoline;
            frame->cs = ASTEROID_KERNEL_CODE_SELECTOR;
            frame->rflags = (frame->rflags & ~0x3000ULL) & ~0x200ULL;
            frame->rflags |= 0x2ULL;
            break;
        default:
            /* Linux-compatible ENOSYS value; returned as a negative result. */
            frame->rax = (uint64_t)(int64_t)-38;
            break;
    }
}

bool asteroid_syscall_user_test_seen(void) {
    return user_test_seen;
}

int64_t asteroid_syscall_user_test_exit_code(void) {
    return user_test_exit_code;
}

void asteroid_syscall_init(void) {
    /* The DPL-3 interrupt gate is installed by asteroid_idt_init(). */
}
