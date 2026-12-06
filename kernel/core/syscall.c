#include <stdint.h>
#include <stddef.h>
#include <asteroid/process.h>
#include <asteroid/random.h>
#include <asteroid/timer.h>
#include <asteroid/syscall.h>
#include <asteroid/arch.h>
#include <asteroid/keyboard.h>
#include <asteroid/vfs.h>
#include <asteroid/heap.h>
#include <asteroid/persistfs.h>
#include <asteroid/user_range.h>
#include <asteroid/net.h>
#include <asteroid/udp.h>
#include <asteroid/tcp_stack.h>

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
        uintptr_t source;
        if (!asteroid_user_address_add(address, i, &source) ||
            !asteroid_process_copy_from_user(&path[i], source, 1U))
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
            if (!asteroid_process_has_capability(asteroid_process_current_pid(), ASTEROID_CAP_PROCESS_WAIT)) { frame->rax = (uint64_t)(int64_t)-13; break; }
            int32_t child_status = 0;
            int32_t wait_result = asteroid_process_wait((asteroid_pid_t)frame->rdi,
                                                        &child_status);
            frame->rdx = (uint64_t)(int64_t)child_status;
            frame->rax = (uint64_t)(int64_t)wait_result;
            break;
        }

        case ASTEROID_SYS_WRITE: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            if (!asteroid_process_has_capability(asteroid_process_current_pid(), ASTEROID_CAP_CONSOLE_WRITE)) { frame->rax = (uint64_t)(int64_t)-13; break; }
            if (frame->rsi > 4096U) { frame->rax = (uint64_t)(int64_t)-22; break; }
            char buffer[128];
            size_t total = (size_t)frame->rsi, done = 0;
            while (done < total) {
                size_t chunk = total - done;
                if (chunk > sizeof(buffer)) chunk = sizeof(buffer);
                uintptr_t source;
                if (!asteroid_user_address_add((uintptr_t)frame->rdi, done, &source) ||
                    !asteroid_process_copy_from_user(buffer, source, chunk)) {
                    /* A later chunk may fault after earlier bytes were emitted.
                       Report the completed byte count, or EFAULT if none were
                       copied, rather than leaking the syscall number in RAX. */
                    frame->rax = done != 0U ? done : (uint64_t)(int64_t)-14;
                    break;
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
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            if (!asteroid_process_has_capability(asteroid_process_current_pid(), ASTEROID_CAP_CONSOLE_READ)) { frame->rax = (uint64_t)(int64_t)-13; break; }
            if (frame->rsi != 1U) { frame->rax = (uint64_t)(int64_t)-22; break; }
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
            if (!asteroid_process_has_capability(asteroid_process_current_pid(), ASTEROID_CAP_FILESYSTEM_READ) ||
                !asteroid_process_has_capability(asteroid_process_current_pid(), ASTEROID_CAP_CONSOLE_WRITE)) {
                frame->rax = (uint64_t)(int64_t)-13; break;
            }
            char path[ASTEROID_VFS_PATH_MAX];
            if (!copy_user_path((uintptr_t)frame->rdi, path, sizeof(path))) {
                frame->rax = (uint64_t)(int64_t)-14;
                break;
            }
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
            if (!asteroid_process_has_capability(asteroid_process_current_pid(), ASTEROID_CAP_FILESYSTEM_WRITE)) { frame->rax = (uint64_t)(int64_t)-13; break; }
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
            if (!asteroid_process_has_capability(asteroid_process_current_pid(), ASTEROID_CAP_FILESYSTEM_DELETE)) { frame->rax = (uint64_t)(int64_t)-13; break; }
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
        case ASTEROID_SYS_UDP_BIND: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            asteroid_pid_t pid = asteroid_process_current_pid();
            if (!asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_BIND)) {
                frame->rax = (uint64_t)(int64_t)-13; break;
            }
            if (frame->rdi == 0U || frame->rdi > 65535U) {
                frame->rax = (uint64_t)(int64_t)-22; break;
            }
            frame->rax = asteroid_udp_bind_process(pid, (uint16_t)frame->rdi)
                ? 0U : (uint64_t)(int64_t)-98;
            break;
        }
        case ASTEROID_SYS_UDP_UNBIND: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            asteroid_pid_t pid = asteroid_process_current_pid();
            if (!asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_BIND)) {
                frame->rax = (uint64_t)(int64_t)-13; break;
            }
            if (frame->rdi == 0U || frame->rdi > 65535U) {
                frame->rax = (uint64_t)(int64_t)-22; break;
            }
            frame->rax = asteroid_udp_unbind_process(pid, (uint16_t)frame->rdi)
                ? 0U : (uint64_t)(int64_t)-9;
            break;
        }
        case ASTEROID_SYS_UDP_SEND: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            asteroid_pid_t pid = asteroid_process_current_pid();
            if (!asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_SEND)) {
                frame->rax = (uint64_t)(int64_t)-13; break;
            }
            if (frame->rdi > UINT32_MAX || frame->rsi == 0U ||
                frame->rsi > 65535U || frame->rdx == 0U ||
                frame->rdx > 65535U || frame->r8 > ASTEROID_UDP_USER_PAYLOAD_MAX) {
                frame->rax = (uint64_t)(int64_t)-22; break;
            }
            if (!asteroid_udp_process_owns_port(pid, (uint16_t)frame->rsi)) {
                frame->rax = (uint64_t)(int64_t)-13; break;
            }
            uint8_t payload[ASTEROID_UDP_USER_PAYLOAD_MAX];
            size_t length = (size_t)frame->r8;
            if (length != 0U &&
                !asteroid_process_copy_from_user(payload, (uintptr_t)frame->r10, length)) {
                frame->rax = (uint64_t)(int64_t)-14; break;
            }
            int32_t result = asteroid_net_udp_send((uint16_t)frame->rsi,
                (uint32_t)frame->rdi, (uint16_t)frame->rdx, payload,
                (uint32_t)length);
            frame->rax = (uint64_t)(int64_t)result;
            break;
        }
        case ASTEROID_SYS_UDP_RECV: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            asteroid_pid_t pid = asteroid_process_current_pid();
            if (!asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_RECEIVE)) {
                frame->rax = (uint64_t)(int64_t)-13; break;
            }
            if (!asteroid_process_user_buffer_writable((uintptr_t)frame->rdi,
                    sizeof(asteroid_udp_user_datagram_t))) {
                frame->rax = (uint64_t)(int64_t)-14; break;
            }
            asteroid_udp_user_datagram_t datagram;
            int32_t result = asteroid_udp_receive_process(pid, &datagram);
            if (result == 0 &&
                !asteroid_process_copy_to_user((uintptr_t)frame->rdi,
                    &datagram, sizeof(datagram))) result = -14;
            frame->rax = (uint64_t)(int64_t)result;
            break;
        }
        case ASTEROID_SYS_TCP_LISTEN: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            asteroid_pid_t pid = asteroid_process_current_pid();
            if (!asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_BIND)) {
                frame->rax = (uint64_t)(int64_t)-13; break;
            }
            if (frame->rdi == 0U || frame->rdi > 65535U) {
                frame->rax = (uint64_t)(int64_t)-22; break;
            }
            frame->rax = asteroid_tcp_listen_process(pid, (uint16_t)frame->rdi)
                ? 0U : (uint64_t)(int64_t)-98;
            break;
        }
        case ASTEROID_SYS_TCP_UNLISTEN: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            asteroid_pid_t pid = asteroid_process_current_pid();
            if (!asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_BIND)) {
                frame->rax = (uint64_t)(int64_t)-13; break;
            }
            if (frame->rdi == 0U || frame->rdi > 65535U) {
                frame->rax = (uint64_t)(int64_t)-22; break;
            }
            frame->rax = asteroid_tcp_unlisten_process(pid, (uint16_t)frame->rdi)
                ? 0U : (uint64_t)(int64_t)-9;
            break;
        }
        case ASTEROID_SYS_TCP_ACCEPT: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            asteroid_pid_t pid = asteroid_process_current_pid();
            if (!asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_RECEIVE)) {
                frame->rax = (uint64_t)(int64_t)-13; break;
            }
            if (frame->rdi == 0U || frame->rdi > 65535U) {
                frame->rax = (uint64_t)(int64_t)-22; break;
            }
            uint32_t socket_id = 0U;
            int32_t result = asteroid_tcp_accept_process(pid,
                (uint16_t)frame->rdi, &socket_id);
            frame->rax = result == 0 ? socket_id : (uint64_t)(int64_t)result;
            break;
        }
        case ASTEROID_SYS_TCP_SEND: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            asteroid_pid_t pid = asteroid_process_current_pid();
            if (!asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_SEND)) {
                frame->rax = (uint64_t)(int64_t)-13; break;
            }
            if (frame->rdi > UINT32_MAX || frame->rdx == 0U ||
                frame->rdx > ASTEROID_TCP_BUFFER_MAX) {
                frame->rax = (uint64_t)(int64_t)-22; break;
            }
            uint8_t payload[ASTEROID_TCP_BUFFER_MAX];
            if (!asteroid_process_copy_from_user(payload,
                    (uintptr_t)frame->rsi, (size_t)frame->rdx)) {
                frame->rax = (uint64_t)(int64_t)-14; break;
            }
            int32_t result = asteroid_tcp_send_process(pid, (uint32_t)frame->rdi,
                payload, (uint32_t)frame->rdx);
            frame->rax = (uint64_t)(int64_t)result;
            break;
        }
        case ASTEROID_SYS_TCP_RECV: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            asteroid_pid_t pid = asteroid_process_current_pid();
            if (!asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_RECEIVE)) {
                frame->rax = (uint64_t)(int64_t)-13; break;
            }
            if (frame->rdi > UINT32_MAX || frame->rdx == 0U ||
                frame->rdx > ASTEROID_TCP_BUFFER_MAX ||
                !asteroid_process_user_buffer_writable((uintptr_t)frame->rsi,
                    (size_t)frame->rdx)) {
                frame->rax = (uint64_t)(int64_t)-14; break;
            }
            uint8_t payload[ASTEROID_TCP_BUFFER_MAX];
            int32_t result = asteroid_tcp_receive_process(pid, (uint32_t)frame->rdi,
                payload, (uint32_t)frame->rdx);
            if (result > 0 &&
                !asteroid_process_copy_to_user((uintptr_t)frame->rsi,
                    payload, (size_t)result)) result = -14;
            frame->rax = (uint64_t)(int64_t)result;
            break;
        }
        case ASTEROID_SYS_TCP_CONNECT: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            asteroid_pid_t pid = asteroid_process_current_pid();
            if (!asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_SEND)) {
                frame->rax = (uint64_t)(int64_t)-13; break;
            }
            if (frame->rdi == 0U || frame->rdi > 65535U ||
                frame->rsi == 0U || frame->rsi > UINT32_MAX ||
                frame->rdx == 0U || frame->rdx > 65535U) {
                frame->rax = (uint64_t)(int64_t)-22; break;
            }
            uint32_t socket_id = 0U;
            int32_t result = asteroid_tcp_connect_process(pid,
                (uint16_t)frame->rdi, (uint32_t)frame->rsi,
                (uint16_t)frame->rdx, &socket_id);
            frame->rax = result == 0 ? socket_id : (uint64_t)(int64_t)result;
            break;
        }
        case ASTEROID_SYS_TCP_STATUS: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            asteroid_pid_t pid = asteroid_process_current_pid();
            if (!asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_SEND) &&
                !asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_RECEIVE)) {
                frame->rax = (uint64_t)(int64_t)-13; break;
            }
            if (frame->rdi == 0U || frame->rdi > UINT32_MAX) {
                frame->rax = (uint64_t)(int64_t)-22; break;
            }
            frame->rax = asteroid_tcp_status_process(pid, (uint32_t)frame->rdi);
            break;
        }
        case ASTEROID_SYS_TCP_WAIT: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            asteroid_pid_t pid = asteroid_process_current_pid();
            if (!asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_SEND) &&
                !asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_RECEIVE)) {
                frame->rax = (uint64_t)(int64_t)-13; break;
            }
            if (frame->rdi == 0U || frame->rdi > UINT32_MAX ||
                frame->rsi == 0U || frame->rsi > 0x0FU) {
                frame->rax = (uint64_t)(int64_t)-22; break;
            }
            uint64_t started = asteroid_timer_ticks();
            uint64_t timeout = frame->rdx;
            for (;;) {
                int32_t status = asteroid_tcp_status_process(pid, (uint32_t)frame->rdi);
                if (status < 0) {
                    frame->rax = (uint64_t)(int64_t)status;
                    break;
                }
                uint32_t ready = (uint32_t)status & (uint32_t)frame->rsi;
                if (ready != 0U) {
                    frame->rax = ready;
                    break;
                }
                if (timeout != 0U &&
                    asteroid_timer_ticks() - started >= timeout) {
                    frame->rax = 0U;
                    break;
                }
                /* Sleep until a timer/network scheduling opportunity. The
                   timer preempts this task, allowing the kernel poll loop to
                   service RX and advance TCP before this wait is resumed. */
                __asm__ volatile ("sti; hlt; cli" : : : "memory");
            }
            break;
        }
        case ASTEROID_SYS_RANDOM_BYTES: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            asteroid_pid_t pid = asteroid_process_current_pid();
            if (!asteroid_process_has_capability(pid, ASTEROID_CAP_RANDOM)) {
                frame->rax = (uint64_t)(int64_t)-13;
                break;
            }
            uintptr_t destination = (uintptr_t)frame->rdi;
            uint64_t requested = frame->rsi;
            if (requested > 4096U) {
                frame->rax = (uint64_t)(int64_t)-22;
                break;
            }
            if (requested == 0U) {
                frame->rax = 0U;
                break;
            }
            if (!asteroid_process_user_buffer_writable(destination,
                                                        (size_t)requested)) {
                frame->rax = (uint64_t)(int64_t)-14;
                break;
            }
            if (!asteroid_random_is_ready()) {
                frame->rax = (uint64_t)(int64_t)-11;
                break;
            }
            uint8_t random_buffer[128];
            uint64_t written = 0U;
            while (written < requested) {
                uint32_t chunk = (uint32_t)(requested - written);
                if (chunk > sizeof(random_buffer))
                    chunk = (uint32_t)sizeof(random_buffer);
                if (!asteroid_random_fill(random_buffer, chunk)) {
                    for (uint32_t i = 0; i < chunk; ++i)
                        random_buffer[i] = 0U;
                    frame->rax = written != 0U
                        ? written : (uint64_t)(int64_t)-11;
                    break;
                }
                if (!asteroid_process_copy_to_user(destination + (uintptr_t)written,
                                                   random_buffer, chunk)) {
                    for (uint32_t i = 0; i < chunk; ++i)
                        random_buffer[i] = 0U;
                    frame->rax = written != 0U
                        ? written : (uint64_t)(int64_t)-14;
                    break;
                }
                for (uint32_t i = 0; i < chunk; ++i)
                    random_buffer[i] = 0U;
                written += chunk;
                frame->rax = written;
            }
            break;
        }
        case ASTEROID_SYS_TCP_CLOSE: {
            if (!from_user) { frame->rax = (uint64_t)(int64_t)-1; break; }
            asteroid_pid_t pid = asteroid_process_current_pid();
            /* Closing an owned TCP socket must also be possible for a
               send-only or receive-only client. The stack verifies socket
               ownership by PID, so this does not grant access to other
               processes' connections. */
            if (!asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_BIND) &&
                !asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_SEND) &&
                !asteroid_process_has_capability(pid, ASTEROID_CAP_NETWORK_RECEIVE)) {
                frame->rax = (uint64_t)(int64_t)-13; break;
            }
            if (frame->rdi > UINT32_MAX) {
                frame->rax = (uint64_t)(int64_t)-22; break;
            }
            int32_t result = asteroid_tcp_close_process_socket(pid,
                (uint32_t)frame->rdi);
            frame->rax = (uint64_t)(int64_t)result;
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

            /* Return through a kernel trampoline, which restores the saved
             * scheduler stack before the suspended process C call resumes. */
            frame->rip = (uint64_t)(uintptr_t)asteroid_user_return_trampoline;
            frame->cs = ASTEROID_KERNEL_CODE_SELECTOR;
            frame->rflags = 0x2U;
            /* The trampoline switches from the TSS interrupt stack to the
               saved scheduler-task stack. Pass the saved-RSP slot in RDI;
               do not make IRETQ treat the user stack as a kernel continuation. */
            frame->rdi = (uint64_t)(uintptr_t)saved_rsp_slot;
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
