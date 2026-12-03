#include <stdint.h>
#include <stddef.h>
#include <asteroid/process.h>
#include <asteroid/timer.h>
#include <asteroid/syscall.h>
#include <asteroid/arch.h>

struct asteroid_interrupt_frame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rsi, rdi, rbp, rdx, rcx, rbx, rax;
    uint64_t vector, error_code, rip, cs, rflags, rsp, ss;
};

extern void asteroid_user_return_trampoline(void);
static bool user_getpid_ok, user_exit_seen;
static int32_t user_exit_code;

void asteroid_syscall_dispatch(void *raw_frame) {
    struct asteroid_interrupt_frame *frame =
        (struct asteroid_interrupt_frame *)raw_frame;
    if (frame == 0) return;

    bool from_user = (frame->cs & 3U) == 3U;
    switch ((asteroid_syscall_number_t)frame->rax) {
        case ASTEROID_SYS_GETPID:
            frame->rax = asteroid_process_current_pid();
            if (from_user && frame->rax == 1U) user_getpid_ok = true;
            break;
        case ASTEROID_SYS_TICKS:
            frame->rax = asteroid_timer_ticks();
            break;
        case ASTEROID_SYS_WAITPID: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            int32_t child_status = 0;
            int32_t wait_result = asteroid_process_wait((asteroid_pid_t)frame->rdi,
                                                        &child_status);
            frame->rdx = (uint64_t)(int64_t)child_status;
            frame->rax = (uint64_t)(int64_t)wait_result;
            break;
        }
        case ASTEROID_SYS_EXIT:
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            uintptr_t *saved_rsp_slot = asteroid_process_user_return_rsp_slot();
            if (saved_rsp_slot == NULL || *saved_rsp_slot == 0) {
                frame->rax = (uint64_t)(int64_t)-1;
                break;
            }
            user_exit_code = (int32_t)frame->rdi;
            user_exit_seen = true;
            /* PID 1 is the kernel bootstrap context used by the Ring 3
             * syscall smoke test, not a schedulable user process. Returning
             * from that test must not retire the kernel's own process record.
             * Real user processes (PID >= 2) are marked EXITED normally. */
            if (asteroid_process_current_pid() != 1U &&
                !asteroid_process_exit_current(user_exit_code)) {
                frame->rax = (uint64_t)(int64_t)-1;
                break;
            }

            /* Each process owns its saved kernel return stack. Build a complete
             * ring-0 IRET frame before returning through the trampoline. */
            frame->rip = (uint64_t)(uintptr_t)asteroid_user_return_trampoline;
            frame->cs = ASTEROID_KERNEL_CODE_SELECTOR;
            frame->rflags = 0x2U;
            frame->rsp = *saved_rsp_slot;
            frame->ss = ASTEROID_KERNEL_DATA_SELECTOR;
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

void asteroid_syscall_user_test_reset(void) { user_getpid_ok = false; user_exit_seen = false; user_exit_code = -1; }
bool asteroid_syscall_user_test_passed(void) { return user_getpid_ok && user_exit_seen; }
int32_t asteroid_syscall_user_test_exit_code(void) { return user_exit_code; }
