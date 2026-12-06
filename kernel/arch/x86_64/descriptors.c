#include <stddef.h>
#include <stdint.h>
#include <asteroid/arch.h>
#include <asteroid/timer.h>
#include <asteroid/keyboard.h>
#include <asteroid/mouse.h>
#include <asteroid/scheduler.h>
#include <asteroid/syscall.h>
#include <asteroid/process.h>

struct interrupt_frame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rsi, rdi, rbp, rdx, rcx, rbx, rax;
    uint64_t vector, error_code, rip, cs, rflags, rsp, ss;
};

struct __attribute__((packed)) gdt_pointer { uint16_t limit; uint64_t base; };
struct __attribute__((packed)) idt_entry {
    uint16_t offset_low, selector;
    uint8_t ist, type_attributes;
    uint16_t offset_mid;
    uint32_t offset_high, reserved;
};
struct __attribute__((packed)) idt_pointer { uint16_t limit; uint64_t base; };

struct __attribute__((packed)) tss64 {
    uint32_t reserved0;
    uint64_t rsp0, rsp1, rsp2;
    uint64_t reserved1;
    uint64_t ist1, ist2, ist3, ist4, ist5, ist6, ist7;
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t io_map_base;
};

static uint64_t gdt[8] __attribute__((aligned(16)));
static struct tss64 tss __attribute__((aligned(16)));
static struct idt_entry idt[256] __attribute__((aligned(16)));

extern void asteroid_gdt_load(const struct gdt_pointer *pointer);
extern void asteroid_isr_stub_table(void);
extern void asteroid_isr128(void);
extern void asteroid_isr44(void);
extern void asteroid_user_return_trampoline(void);

static void gdt_set_tss(uint64_t base, uint32_t limit) {
    gdt[6] = ((uint64_t)(limit & 0xFFFFU)) |
             ((base & 0xFFFFFFULL) << 16) |
             (0x89ULL << 40) |
             ((uint64_t)((limit >> 16) & 0x0FU) << 48) |
             (((base >> 24) & 0xFFULL) << 56);
    gdt[7] = base >> 32;
}

static void idt_set_gate(uint8_t vector, uintptr_t handler) {
    idt[vector].offset_low = (uint16_t)(handler & 0xFFFF);
    idt[vector].selector = ASTEROID_KERNEL_CODE_SELECTOR;
    idt[vector].ist = 0;
    idt[vector].type_attributes = 0x8E;
    idt[vector].offset_mid = (uint16_t)((handler >> 16) & 0xFFFF);
    idt[vector].offset_high = (uint32_t)((handler >> 32) & 0xFFFFFFFF);
    idt[vector].reserved = 0;
}

void asteroid_gdt_debug_user_segments(void);

void asteroid_gdt_init(void) {
    gdt[0] = 0;
    gdt[1] = 0x00AF9A000000FFFFULL; /* Ring 0 code. */
    gdt[2] = 0x00CF92000000FFFFULL; /* Ring 0 data. */
    gdt[3] = 0x008FF3000000FFFFULL; /* Ring 3 data/SS: D/B=0 for long mode. */
    gdt[4] = 0x00AFFA000000FFFFULL; /* Ring 3 code. */
    gdt[5] = 0;                    /* Unused: canonical Ring 3 SS is 0x1B. */

    __asm__ volatile ("mov %%rsp, %0" : "=r"(tss.rsp0));
    tss.io_map_base = sizeof(tss);
    gdt_set_tss((uint64_t)(uintptr_t)&tss, sizeof(tss) - 1U);

    struct gdt_pointer pointer = {
        .limit = (uint16_t)(sizeof(gdt) - 1),
        .base = (uint64_t)(uintptr_t)gdt
    };
    asteroid_gdt_load(&pointer);
    asteroid_gdt_debug_user_segments();
}

void asteroid_tss_set_kernel_stack(uintptr_t stack_top) {
    if (stack_top == 0 || (stack_top & 0xFULL) != 0) return;
    tss.rsp0 = (uint64_t)stack_top;
}

uintptr_t asteroid_tss_get_kernel_stack(void) {
    return (uintptr_t)tss.rsp0;
}

void asteroid_idt_init(void) {
    uintptr_t *stubs = (uintptr_t *)&asteroid_isr_stub_table;
    for (uint16_t vector = 0; vector < 34; vector++) {
        idt_set_gate((uint8_t)vector, stubs[vector]);
    }
    idt_set_gate(44, (uintptr_t)asteroid_isr44);
    idt_set_gate(128, (uintptr_t)asteroid_isr128);
    idt[128].type_attributes = 0xEE;

    struct idt_pointer pointer = {
        .limit = (uint16_t)(sizeof(idt) - 1),
        .base = (uint64_t)(uintptr_t)idt
    };
    __asm__ volatile ("lidt %0" : : "m"(pointer));
}

static void serial_write_hex64(uint64_t value) {
    static const char digits[] = "0123456789ABCDEF";
    char buffer[16];
    for (uint32_t i = 0; i < 16; i++) {
        buffer[15U - i] = digits[value & 0xFULL];
        value >>= 4;
    }
    for (uint32_t i = 0; i < 16; i++) {
        char one[2] = { buffer[i], '\0' };
        asteroid_serial_write(one);
    }
}

void asteroid_gdt_debug_user_segments(void) {
    uint64_t data_access = 0, code_access = 0, stack_access = 0;
    uint8_t data_valid = 0, code_valid = 0, stack_valid = 0;
    __asm__ volatile ("lar %2, %0; setz %1"
                      : "=&r"(data_access), "=qm"(data_valid)
                      : "r"((uint16_t)ASTEROID_USER_DATA_SELECTOR) : "cc");
    __asm__ volatile ("lar %2, %0; setz %1"
                      : "=&r"(code_access), "=qm"(code_valid)
                      : "r"((uint16_t)ASTEROID_USER_CODE_SELECTOR) : "cc");
    __asm__ volatile ("lar %2, %0; setz %1"
                      : "=&r"(stack_access), "=qm"(stack_valid)
                      : "r"((uint16_t)ASTEROID_USER_STACK_SELECTOR) : "cc");
    asteroid_serial_write("ASTEROID OS: USER_DATA_GDT=0x");
    serial_write_hex64(gdt[3]);
    asteroid_serial_write(" LAR_VALID=");
    asteroid_serial_write(data_valid ? "1" : "0");
    asteroid_serial_write(" ACCESS=0x");
    serial_write_hex64(data_access);
    asteroid_serial_write(" USER_CODE_GDT=0x");
    serial_write_hex64(gdt[4]);
    asteroid_serial_write(" LAR_VALID=");
    asteroid_serial_write(code_valid ? "1" : "0");
    asteroid_serial_write(" ACCESS=0x");
    serial_write_hex64(code_access);
    asteroid_serial_write(" USER_STACK_GDT=0x");
    serial_write_hex64(gdt[3]);
    asteroid_serial_write(" LAR_VALID=");
    asteroid_serial_write(stack_valid ? "1" : "0");
    asteroid_serial_write(" ACCESS=0x");
    serial_write_hex64(stack_access);
    asteroid_serial_write("\r\n");
}

void asteroid_exception_dispatch(struct interrupt_frame *frame) {
    /* A fault raised at CPL3 belongs to that process, not the kernel.
       Redirect the exception return to the saved kernel continuation so the
       normal task trampoline can retire the task and preserve its exit code. */
    if ((frame->cs & 3U) == 3U && frame->vector < 32U) {
        uintptr_t *saved_rsp = asteroid_process_user_return_rsp_slot();
        int32_t fault_code = -((int32_t)frame->vector + 1);
        if (saved_rsp != NULL && *saved_rsp != 0 &&
            asteroid_process_exit_current(fault_code)) {
            frame->rip = (uint64_t)(uintptr_t)asteroid_user_return_trampoline;
            frame->cs = ASTEROID_KERNEL_CODE_SELECTOR;
            frame->rflags = 0x2U;
            frame->rdi = (uint64_t)(uintptr_t)saved_rsp;
            frame->ss = ASTEROID_KERNEL_DATA_SELECTOR;
            return;
        }
    }
    if (frame->vector == 13) {
        asteroid_serial_write("\r\nASTEROID OS: GP_ERROR=0x");
        serial_write_hex64(frame->error_code);
        asteroid_serial_write(" RIP=0x");
        serial_write_hex64(frame->rip);
        asteroid_serial_write(" CS=0x");
        serial_write_hex64(frame->cs);
        asteroid_serial_write(" RFLAGS=0x");
        serial_write_hex64(frame->rflags);
    }
    if (frame->vector == 14) {
        uint64_t cr2;
        __asm__ volatile ("mov %%cr2, %0" : "=r"(cr2));
        asteroid_serial_write("\r\nASTEROID OS: PAGE_FAULT_CR2=0x");
        serial_write_hex64(cr2);
        asteroid_serial_write(" ERROR=0x");
        serial_write_hex64(frame->error_code);
        asteroid_serial_write(" RIP=0x");
        serial_write_hex64(frame->rip);
        asteroid_serial_write(" CS=0x");
        serial_write_hex64(frame->cs);
    }
    if (frame->vector == 32) {
        asteroid_timer_interrupt();
        asteroid_scheduler_on_timer();
        return;
    }
    if (frame->vector == 33) {
        asteroid_keyboard_interrupt();
        return;
    }
    if (frame->vector == 44) {
        asteroid_mouse_interrupt();
        return;
    }
    if (frame->vector == 128) {
        asteroid_syscall_dispatch(frame);
        return;
    }
    static const char *const names[32] = {
        "Divide Error", "Debug", "Non-Maskable Interrupt", "Breakpoint",
        "Overflow", "Bound Range", "Invalid Opcode", "Device Not Available",
        "Double Fault", "Coprocessor Segment Overrun", "Invalid TSS",
        "Segment Not Present", "Stack-Segment Fault", "General Protection Fault",
        "Page Fault", "Reserved", "x87 Floating-Point Exception",
        "Alignment Check", "Machine Check", "SIMD Floating-Point Exception",
        "Virtualization Exception", "Control Protection Exception", "Reserved",
        "Reserved", "Reserved", "Reserved", "Reserved", "Reserved",
        "Hypervisor Injection Exception", "VMM Communication Exception",
        "Security Exception", "Reserved"
    };
    asteroid_serial_write("\r\nASTEROID OS: CPU EXCEPTION: ");
    if (frame->vector < 32) asteroid_serial_write(names[frame->vector]);
    else asteroid_serial_write("Unknown");
    if (frame->vector == 0)
        asteroid_serial_write("\r\nASTEROID OS: TEST_DIVIDE_EXCEPTION_OK\r\n");
    else if (frame->vector == 6)
        asteroid_serial_write("\r\nASTEROID OS: TEST_INVALID_OPCODE_EXCEPTION_OK\r\n");
    asteroid_serial_write("\r\nASTEROID OS: exception handler halted the CPU.\r\n");
    for (;;) __asm__ volatile ("cli; hlt");
}
