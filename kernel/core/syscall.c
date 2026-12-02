#include <stdint.h>
#include <asteroid/process.h>
#include <asteroid/timer.h>
#include <asteroid/syscall.h>

struct asteroid_interrupt_frame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rsi, rdi, rbp, rdx, rcx, rbx, rax;
    uint64_t vector, error_code, rip, cs, rflags;
};

void asteroid_syscall_dispatch(void *raw_frame) {
    struct asteroid_interrupt_frame *frame =
        (struct asteroid_interrupt_frame *)raw_frame;
    if (frame == 0) return;

    switch ((asteroid_syscall_number_t)frame->rax) {
        case ASTEROID_SYS_GETPID:
            frame->rax = asteroid_process_current_pid();
            break;
        case ASTEROID_SYS_TICKS:
            frame->rax = asteroid_timer_ticks();
            break;
        default:
            /* Linux-compatible ENOSYS value; returned as a negative result. */
            frame->rax = (uint64_t)(int64_t)-38;
            break;
    }
}

void asteroid_syscall_init(void) {
    /* The DPL-3 interrupt gate is installed by asteroid_idt_init(). */
}
