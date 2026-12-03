#include <stdint.h>
#include <stddef.h>
#include <asteroid/process.h>
#include <asteroid/timer.h>
#include <asteroid/syscall.h>
#include <asteroid/arch.h>
#include <asteroid/keyboard.h>
#include <asteroid/vfs.h>
#include <asteroid/heap.h>
#include <asteroid/persistfs.h>

struct asteroid_interrupt_frame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rsi, rdi, rbp, rdx, rcx, rbx, rax;
    uint64_t vector, error_code, rip, cs, rflags, rsp, ss;
};

extern void asteroid_user_return_trampoline(void);
static bool user_getpid_ok, user_exit_seen;
static int32_t user_exit_code;

static bool copy_user_path(uintptr_t address, char *path, size_t capacity) {
    if (address == 0 || path == NULL || capacity < 2U) return false;
    for (size_t i = 0; i < capacity; i++) {
        if (!asteroid_process_copy_from_user(&path[i], address + i, 1U))
            return false;
        if (path[i] == '\0') return i != 0;
    }
    return false;
}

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

        case ASTEROID_SYS_WRITE: {
            if (!from_user || frame->rsi > 4096U) { frame->rax = (uint64_t)(int64_t)-1; break; }
            char buffer[128];
            size_t total = (size_t)frame->rsi, done = 0;
            while (done < total) {
                size_t chunk = total - done;
                if (chunk > sizeof(buffer)) chunk = sizeof(buffer);
                if (!asteroid_process_copy_from_user(buffer, (uintptr_t)frame->rdi + done, chunk)) {
                    frame->rax = (uint64_t)(int64_t)-14; done = 0; break;
                }
                for (size_t i = 0; i < chunk; i++) {
                    char one[2] = {buffer[i], '\0'};
                    asteroid_serial_write(one);
                }
                done += chunk;
            }
            if (done != 0 || total == 0) frame->rax = done;
            break;
        }
        case ASTEROID_SYS_READ: {
            if (!from_user || frame->rsi != 1U) { frame->rax = (uint64_t)(int64_t)-1; break; }
            if (!asteroid_process_user_buffer_writable((uintptr_t)frame->rdi, 1U)) {
                frame->rax = (uint64_t)(int64_t)-14; break;
            }
            char character;
            while (!asteroid_keyboard_read_char(&character)) {
                /* Sleep until an IRQ arrives instead of spinning in Ring 3.
                   The timer can still preempt this task while it waits. */
                __asm__ volatile ("sti; hlt; cli" : : : "memory");
            }
            if (!asteroid_process_copy_to_user((uintptr_t)frame->rdi, &character, 1U)) {
                frame->rax = (uint64_t)(int64_t)-14; break;
            }
            frame->rax = 1U;
            break;
        }
        case ASTEROID_SYS_LS:
        case ASTEROID_SYS_CAT: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            char path[ASTEROID_VFS_PATH_MAX];
            size_t n = 0;
            for (; n + 1U < sizeof(path); n++) {
                if (!asteroid_process_copy_from_user(&path[n], (uintptr_t)frame->rdi + n, 1U)) break;
                if (path[n] == '\0') break;
            }
            if (n == 0 || n + 1U >= sizeof(path)) { frame->rax = (uint64_t)(int64_t)-14; break; }
            path[n] = '\0';
            if ((asteroid_syscall_number_t)frame->rax == ASTEROID_SYS_LS) {
                asteroid_vfs_dirent_t entries[4];
                size_t count = asteroid_vfs_list(path, entries, 4U);
                if (count == 0) { frame->rax = (uint64_t)(int64_t)-2; break; }
                for (size_t i = 0; i < count && i < 4U; i++) {
                    asteroid_serial_write(entries[i].name);
                    asteroid_serial_write(entries[i].type == ASTEROID_VFS_DIRECTORY ? "/\r\n" : "\r\n");
                }
                frame->rax = count;
            } else {
                char contents[128];
                size_t total = 0;
                for (;;) {
                    size_t bytes = 0;
                    if (!asteroid_vfs_read(path, total, contents, sizeof(contents), &bytes)) {
                        frame->rax = (uint64_t)(int64_t)-2; break;
                    }
                    if (bytes == 0) { frame->rax = total; break; }
                    for (size_t i = 0; i < bytes; i++) {
                        char one[2] = {contents[i], '\0'};
                        asteroid_serial_write(one);
                    }
                    total += bytes;
                }
            }
            break;
        }
        case ASTEROID_SYS_WRITEFILE: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            char path[ASTEROID_VFS_PATH_MAX];
            if (!copy_user_path((uintptr_t)frame->rdi, path, sizeof(path))) {
                frame->rax = (uint64_t)(int64_t)-14;
                break;
            }
            if (!asteroid_persistfs_is_mounted()) {
                frame->rax = (uint64_t)(int64_t)-19;
                break;
            }
            if (frame->rdx > ASTEROID_SYSCALL_WRITEFILE_MAX) {
                frame->rax = (uint64_t)(int64_t)-22;
                break;
            }
            size_t length = (size_t)frame->rdx;
            void *buffer = asteroid_kmalloc(length == 0 ? 1U : length);
            if (buffer == NULL) { frame->rax = (uint64_t)(int64_t)-12; break; }
            if (!asteroid_process_copy_from_user(buffer, (uintptr_t)frame->rsi, length)) {
                (void)asteroid_kfree(buffer);
                frame->rax = (uint64_t)(int64_t)-14;
                break;
            }
            bool written = asteroid_vfs_write(path, buffer, length);
            (void)asteroid_kfree(buffer);
            frame->rax = written ? length : (uint64_t)(int64_t)-5;
            break;
        }
        case ASTEROID_SYS_DELETEFILE: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            char path[ASTEROID_VFS_PATH_MAX];
            if (!copy_user_path((uintptr_t)frame->rdi, path, sizeof(path))) {
                frame->rax = (uint64_t)(int64_t)-14;
                break;
            }
            if (!asteroid_persistfs_is_mounted()) {
                frame->rax = (uint64_t)(int64_t)-19;
                break;
            }
            frame->rax = asteroid_vfs_delete(path) ? 0U : (uint64_t)(int64_t)-2;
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
            /*
             * The syscall arrived from CPL3, so the CPU built its interrupt
             * frame on the TSS ring-0 stack. Rewriting CS to CPL0 makes IRETQ
             * restore only RIP/CS/RFLAGS; it does NOT load the frame's RSP/SS.
             * Pass the saved kernel-stack slot in RDI so the trampoline can
             * explicitly switch back to the suspended C call stack.
             */
            frame->rdi = (uint64_t)(uintptr_t)saved_rsp_slot;
            frame->rip = (uint64_t)(uintptr_t)asteroid_user_return_trampoline;
            frame->cs = ASTEROID_KERNEL_CODE_SELECTOR;
            frame->rflags = 0x2U;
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
