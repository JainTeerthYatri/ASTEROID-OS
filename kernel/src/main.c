#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <limine.h>
#include <asteroid/arch.h>
#include <asteroid/pmm.h>
#include <asteroid/vmm.h>
#include <asteroid/address_space.h>
#include <asteroid/heap.h>
#include <asteroid/timer.h>
#include <asteroid/keyboard.h>
#include <asteroid/mouse.h>
#include <asteroid/compositor.h>
#include <asteroid/scheduler.h>
#include <asteroid/fpu.h>
#include <asteroid/process.h>
#include <asteroid/syscall.h>
#include <asteroid/block.h>
#include <asteroid/vfs.h>
#include <asteroid/persistfs.h>
#include <asteroid/framebuffer.h>
#include <asteroid/graphics_math.h>
#include <asteroid/graphics_scene.h>
#include <asteroid/driver.h>
#include <asteroid/pci.h>
#include <asteroid/e1000.h>
#include <asteroid/net.h>
#include <asteroid/netbuf.h>
#include <asteroid/udp.h>
#include <asteroid/tcp_stack.h>
#include <asteroid/random.h>
#include <asteroid/firewall.h>
#include <asteroid/net_guard.h>

extern void asteroid_enter_user_mode(uintptr_t user_rip, uintptr_t user_rsp,
                                      uintptr_t *saved_kernel_rsp);

__attribute__((used, section(".limine_requests")))
static volatile uint64_t base_revision[] = LIMINE_BASE_REVISION(6);

__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST_ID,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_request = {
    .id = LIMINE_HHDM_REQUEST_ID,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_module_request module_request = {
    .id = LIMINE_MODULE_REQUEST_ID,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_entropy_request entropy_request = {
    .id = LIMINE_ENTROPY_REQUEST_ID,
    .revision = 0,
    .value_count = 4
};


__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t requests_start[] = LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t requests_end[] = LIMINE_REQUESTS_END_MARKER;

static inline void outb(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void serial_init(void) {
    outb(0x3F8 + 1, 0x00);
    outb(0x3F8 + 3, 0x80);
    outb(0x3F8 + 0, 0x03);
    outb(0x3F8 + 1, 0x00);
    outb(0x3F8 + 3, 0x03);
    outb(0x3F8 + 2, 0xC7);
    outb(0x3F8 + 4, 0x0B);
}

void asteroid_serial_write(const char *text) {
    while (*text != '\0') {
        outb(0x3F8, (uint8_t)*text++);
    }
}

static void serial_write_u32(uint32_t value) {
    char digits[10];
    uint32_t count = 0;
    do {
        digits[count++] = (char)('0' + (value % 10U));
        value /= 10U;
    } while (value != 0 && count < sizeof(digits));
    while (count > 0) {
        char ch[2] = {digits[--count], '\0'};
        asteroid_serial_write(ch);
    }
}

static void halt_forever(void) {
    for (;;) {
        __asm__ volatile ("cli; hlt");
    }
}

static volatile uint32_t fpu_test_a_done;
static volatile uint32_t fpu_test_b_done;
static volatile uint32_t fpu_test_failed;
static const uint32_t fpu_pattern_a[4] __attribute__((aligned(16))) = {
    0xA1A2A3A4U, 0xB1B2B3B4U, 0xC1C2C3C4U, 0xD1D2D3D4U
};
static const uint32_t fpu_pattern_b[4] __attribute__((aligned(16))) = {
    0x11121314U, 0x21222324U, 0x31323334U, 0x41424344U
};

static void fpu_test_task_a(void *argument) {
    (void)argument;
    uint32_t observed[4] __attribute__((aligned(16)));
    __asm__ volatile ("movdqu %0, %%xmm0" : : "m"(fpu_pattern_a) : "memory");
    uint64_t start_tick = asteroid_timer_ticks();
    while (asteroid_timer_ticks() - start_tick < 10U)
        __asm__ volatile ("pause" : : : "memory");
    __asm__ volatile ("movdqu %%xmm0, %0" : "=m"(observed) : : "memory");
    for (size_t i = 0; i < 4U; ++i)
        if (observed[i] != fpu_pattern_a[i]) fpu_test_failed = 1U;
    fpu_test_a_done = 1U;
}

static void fpu_test_task_b(void *argument) {
    (void)argument;
    uint32_t observed[4] __attribute__((aligned(16)));
    __asm__ volatile ("movdqu %0, %%xmm0" : : "m"(fpu_pattern_b) : "memory");
    uint64_t start_tick = asteroid_timer_ticks();
    while (asteroid_timer_ticks() - start_tick < 10U)
        __asm__ volatile ("pause" : : : "memory");
    __asm__ volatile ("movdqu %%xmm0, %0" : "=m"(observed) : : "memory");
    for (size_t i = 0; i < 4U; ++i)
        if (observed[i] != fpu_pattern_b[i]) fpu_test_failed = 1U;
    fpu_test_b_done = 1U;
}

static bool run_ring3_user_smoke_timeout(const char *name, const char *path,
                                         asteroid_capability_mask_t capabilities,
                                         uint64_t timeout_ticks,
                                         bool poll_network) {
    uint64_t saved_flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(saved_flags) : : "memory");
    asteroid_pid_t pid = asteroid_process_create_elf_from_vfs(
        name, path, NULL, NULL);
    if (pid < 2U ||
        (capabilities != 0U &&
         !asteroid_process_grant_capabilities(pid, capabilities))) {
        asteroid_serial_write("ASTEROID OS: RING3_SMOKE_CREATE_FAILED ");
        asteroid_serial_write(name);
        asteroid_serial_write(" PID=");
        serial_write_u32(pid);
        asteroid_serial_write("\\r\\n");
        if ((saved_flags & (1ULL << 9)) != 0U)
            __asm__ volatile ("sti" : : : "memory");
        return false;
    }
    __asm__ volatile ("sti" : : : "memory");
    int32_t exit_code = -999;
    bool completed = false;
    uint64_t deadline = asteroid_timer_ticks() + timeout_ticks;
    while (asteroid_timer_ticks() < deadline) {
        int32_t wait_result = asteroid_process_wait(pid, &exit_code);
        if (wait_result == 0) {
            completed = true;
            break;
        }
        if (poll_network) {
            (void)asteroid_net_poll();
            asteroid_tcp_stack_tick();
        }
        if (wait_result != -11) break;
        __asm__ volatile ("hlt" : : : "memory");
    }
    if ((saved_flags & (1ULL << 9)) != 0U)
        __asm__ volatile ("sti" : : : "memory");
    else
        __asm__ volatile ("cli" : : : "memory");
    if (!completed || exit_code != 0) {
        asteroid_serial_write("ASTEROID OS: RING3_SMOKE_FAILED ");
        asteroid_serial_write(name);
        asteroid_serial_write(" COMPLETED=");
        serial_write_u32(completed ? 1U : 0U);
        asteroid_serial_write(" EXIT=");
        serial_write_u32((uint32_t)exit_code);
        asteroid_serial_write("\\r\\n");
    }
    return completed && exit_code == 0;
}

static bool run_ring3_user_smoke(const char *name, const char *path,
                                 asteroid_capability_mask_t capabilities) {
    return run_ring3_user_smoke_timeout(name, path, capabilities, 200U, false);
}

static volatile bool qemu_dns_response_valid;

static void qemu_dns_receive(uint32_t source_ipv4, uint16_t source_port,
                             const uint8_t *payload, uint32_t payload_length,
                             void *context) {
    (void)context;
    if (source_ipv4 == 0x0A000203U && source_port == 53U &&
        payload != NULL && payload_length >= 12U &&
        payload[0] == 0xA5U && payload[1] == 0x7EU &&
        (payload[2] & 0x80U) != 0U)
        qemu_dns_response_valid = true;
}

/* End-to-end QEMU E1000 test: resolve the SLIRP DNS peer with ARP, send a
   DNS datagram through the egress firewall, and receive its response through
   E1000 RX, ingress filtering, IPv4/UDP parsing, and endpoint delivery. */
static bool qemu_network_dns_self_test(void) {
    static const uint32_t dns_ipv4 = 0x0A000203U;
    static const uint8_t dns_address[4] = {10U, 0U, 2U, 3U};
    static const uint8_t dns_query[] = {
        0xA5U, 0x7EU, 0x01U, 0x00U, 0x00U, 0x01U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x09U, 'l', 'o', 'c', 'a', 'l', 'h', 'o', 's', 't', 0x00U,
        0x00U, 0x01U, 0x00U, 0x01U
    };
    uint8_t peer_mac[6];
    if (!asteroid_firewall_add_rule(ASTEROID_FIREWALL_EGRESS,
            ASTEROID_NET_ETHERTYPE_ARP, ASTEROID_FIREWALL_ALLOW) ||
        !asteroid_firewall_add_rule(ASTEROID_FIREWALL_INGRESS,
            ASTEROID_NET_ETHERTYPE_ARP, ASTEROID_FIREWALL_ALLOW) ||
        asteroid_net_arp_request(dns_ipv4) != 0)
        goto failed;

    uint64_t arp_deadline = asteroid_timer_ticks() + 200U;
    __asm__ volatile ("sti" : : : "memory");
    while (asteroid_timer_ticks() < arp_deadline &&
           !asteroid_net_arp_lookup(dns_address, peer_mac)) {
        (void)asteroid_net_poll();
        __asm__ volatile ("hlt" : : : "memory");
    }
    __asm__ volatile ("cli" : : : "memory");
    if (!asteroid_net_arp_lookup(dns_address, peer_mac) ||
        !asteroid_udp_bind(53000U, qemu_dns_receive, NULL))
        goto failed;

    if (!asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_EGRESS,
            0x0A00020FU, 0xFFFFFFFFU, dns_ipv4, 0xFFFFFFFFU,
            17U, 53000U, 53U, ASTEROID_FIREWALL_ALLOW) ||
        !asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_INGRESS,
            dns_ipv4, 0xFFFFFFFFU, 0x0A00020FU, 0xFFFFFFFFU,
            17U, 53U, 53000U, ASTEROID_FIREWALL_ALLOW) ||
        asteroid_net_udp_send(53000U, dns_ipv4, 53U,
            dns_query, sizeof(dns_query)) != 0) {
        (void)asteroid_udp_unbind(53000U);
        goto failed;
    }

    qemu_dns_response_valid = false;
    uint64_t dns_deadline = asteroid_timer_ticks() + 300U;
    __asm__ volatile ("sti" : : : "memory");
    while (asteroid_timer_ticks() < dns_deadline &&
           !qemu_dns_response_valid) {
        (void)asteroid_net_poll();
        __asm__ volatile ("hlt" : : : "memory");
    }
    __asm__ volatile ("cli" : : : "memory");
    (void)asteroid_udp_unbind(53000U);
    if (!qemu_dns_response_valid) goto failed;
    asteroid_firewall_reset();
    return asteroid_firewall_rule_count() == 0U;

failed:
    __asm__ volatile ("cli" : : : "memory");
    (void)asteroid_udp_unbind(53000U);
    asteroid_firewall_reset();
    return false;
}

static volatile uint32_t scheduler_task_a_runs;
static volatile uint32_t scheduler_task_b_runs;
static volatile uint32_t process_task_a_runs;
static volatile uint32_t process_task_b_runs;
static volatile uint32_t process_kernel_stack_errors;
static volatile uint32_t process_address_space_errors;

/* Fault-injection wrapper used to verify failed metadata writes preserve the
   previously committed file before and after remount. */
static bool persistfs_test_fail_metadata_write;

static bool persistfs_test_read(asteroid_block_device_t *device, uint64_t lba,
                                uint32_t count, void *buffer) {
    asteroid_block_device_t *backing = (asteroid_block_device_t *)device->context;
    return backing != NULL && backing->read_sectors != NULL &&
           backing->read_sectors(backing, lba, count, buffer);
}

static bool persistfs_test_write(asteroid_block_device_t *device, uint64_t lba,
                                 uint32_t count, const void *buffer) {
    asteroid_block_device_t *backing = (asteroid_block_device_t *)device->context;
    /* ASTFS reserves sectors 0..17 for superblocks and metadata tables.
       File payloads begin at sector 18. Fail the metadata commit only. */
    if (persistfs_test_fail_metadata_write && lba < 18U) {
        persistfs_test_fail_metadata_write = false;
        return false;
    }
    return backing != NULL && backing->write_sectors != NULL &&
           backing->write_sectors(backing, lba, count, buffer);
}

static bool persistfs_test_flush(asteroid_block_device_t *device) {
    asteroid_block_device_t *backing = (asteroid_block_device_t *)device->context;
    return backing != NULL && backing->flush != NULL && backing->flush(backing);
}

static void scheduler_test_task_a(void *argument) {
    (void)argument;
    for (uint32_t i = 0; i < 3; i++) {
        uint64_t start = asteroid_timer_ticks();
        while (asteroid_timer_ticks() < start + 3U) __asm__ volatile ("pause");
        scheduler_task_a_runs++;
    }
}

static void scheduler_test_task_b(void *argument) {
    (void)argument;
    for (uint32_t i = 0; i < 3; i++) {
        uint64_t start = asteroid_timer_ticks();
        while (asteroid_timer_ticks() < start + 3U) __asm__ volatile ("pause");
        scheduler_task_b_runs++;
    }
}

static void process_test_task_a(void *argument) {
    (void)argument;
    uint64_t expected_root = asteroid_process_address_space_root(asteroid_process_current_pid());
    if (asteroid_tss_get_kernel_stack() != asteroid_scheduler_current_kernel_stack_top())
        process_kernel_stack_errors++;
    if (expected_root == 0 ||
        asteroid_scheduler_current_address_space_root() != expected_root ||
        asteroid_scheduler_hardware_address_space_root() != expected_root)
        process_address_space_errors++;
    for (uint32_t i = 0; i < 2; i++) {
        uint64_t start = asteroid_timer_ticks();
        while (asteroid_timer_ticks() < start + 2U) __asm__ volatile ("pause");
        process_task_a_runs++;
    }
}

static void process_test_task_b(void *argument) {
    (void)argument;
    uint64_t expected_root = asteroid_process_address_space_root(asteroid_process_current_pid());
    if (asteroid_tss_get_kernel_stack() != asteroid_scheduler_current_kernel_stack_top())
        process_kernel_stack_errors++;
    if (expected_root == 0 ||
        asteroid_scheduler_current_address_space_root() != expected_root ||
        asteroid_scheduler_hardware_address_space_root() != expected_root)
        process_address_space_errors++;
    for (uint32_t i = 0; i < 2; i++) {
        uint64_t start = asteroid_timer_ticks();
        while (asteroid_timer_ticks() < start + 2U) __asm__ volatile ("pause");
        process_task_b_runs++;
    }
}

static bool framebuffer_self_test(void) {
    uint8_t storage[64] = {0};
    struct limine_framebuffer fake = {
        .address = storage, .width = 4, .height = 4, .pitch = 16,
        .bpp = 32, .memory_model = LIMINE_FRAMEBUFFER_RGB,
        .red_mask_size = 8, .red_mask_shift = 16,
        .green_mask_size = 8, .green_mask_shift = 8,
        .blue_mask_size = 8, .blue_mask_shift = 0
    };
    asteroid_framebuffer_t test_fb;

    if (!asteroid_framebuffer_init(&test_fb, &fake) ||
        !asteroid_framebuffer_put_pixel(&test_fb, 1, 1, 255, 0, 0) ||
        storage[20] != 0 || storage[21] != 0 ||
        storage[22] != 255 || storage[23] != 0 ||
        asteroid_framebuffer_put_pixel(&test_fb, 4, 1, 0, 0, 0) ||
        !asteroid_framebuffer_fill_rect(&test_fb, 3, 3, UINT64_MAX,
                                        UINT64_MAX, 0, 255, 0) ||
        storage[60] != 0 || storage[61] != 255 || storage[62] != 0) {
        return false;
    }

    uint8_t storage24[48] = {0};
    fake.address = storage24;
    fake.bpp = 24;
    fake.pitch = 12;
    if (!asteroid_framebuffer_init(&test_fb, &fake) ||
        !asteroid_framebuffer_put_pixel(&test_fb, 1, 1, 255, 0, 0) ||
        storage24[15] != 0 || storage24[16] != 0 ||
        storage24[17] != 255) {
        return false;
    }

    fake.address = storage;
    fake.bpp = 16;
    fake.pitch = 16;
    if (asteroid_framebuffer_init(&test_fb, &fake)) return false;
    fake.bpp = 32;
    fake.pitch = 15;
    if (asteroid_framebuffer_init(&test_fb, &fake)) return false;
    fake.pitch = 16;
    fake.green_mask_shift = 16;
    if (asteroid_framebuffer_init(&test_fb, &fake)) return false;
    if (asteroid_framebuffer_init(&test_fb, NULL)) return false;
    return true;
}

static bool graphics_math_self_test(void) {
    asteroid_gfx_vec3_t a = {ASTEROID_GFX_FIXED_ONE, 2 * ASTEROID_GFX_FIXED_ONE,
                             3 * ASTEROID_GFX_FIXED_ONE};
    asteroid_gfx_vec3_t b = {4 * ASTEROID_GFX_FIXED_ONE, 5 * ASTEROID_GFX_FIXED_ONE,
                             6 * ASTEROID_GFX_FIXED_ONE};
    asteroid_gfx_vec3_t result;
    asteroid_gfx_fixed_t scalar;
    asteroid_gfx_mat4_t identity, translated, product;

    if (!asteroid_gfx_fixed_from_int(7, &scalar) ||
        scalar != 7 * ASTEROID_GFX_FIXED_ONE ||
        asteroid_gfx_fixed_from_int(32768, &scalar) ||
        !asteroid_gfx_vec3_add(&a, &b, &result) ||
        result.x != 5 * ASTEROID_GFX_FIXED_ONE ||
        result.y != 7 * ASTEROID_GFX_FIXED_ONE ||
        result.z != 9 * ASTEROID_GFX_FIXED_ONE ||
        !asteroid_gfx_vec3_subtract(&b, &a, &result) ||
        result.x != 3 * ASTEROID_GFX_FIXED_ONE ||
        result.y != 3 * ASTEROID_GFX_FIXED_ONE ||
        result.z != 3 * ASTEROID_GFX_FIXED_ONE ||
        !asteroid_gfx_vec3_dot(&a, &b, &scalar) ||
        scalar != 32 * ASTEROID_GFX_FIXED_ONE ||
        !asteroid_gfx_vec3_scale(&a, ASTEROID_GFX_FIXED_ONE / 2, &result) ||
        result.x != ASTEROID_GFX_FIXED_ONE / 2 ||
        result.y != ASTEROID_GFX_FIXED_ONE ||
        result.z != 3 * ASTEROID_GFX_FIXED_ONE / 2) return false;

    if (asteroid_gfx_vec3_add(&(asteroid_gfx_vec3_t){INT32_MAX, 0, 0},
                              &(asteroid_gfx_vec3_t){1, 0, 0}, &result))
        return false;

    asteroid_gfx_mat4_identity(&identity);
    translated = identity;
    translated.m[0][3] = 3 * ASTEROID_GFX_FIXED_ONE;
    translated.m[1][3] = -2 * ASTEROID_GFX_FIXED_ONE;
    translated.m[2][3] = ASTEROID_GFX_FIXED_ONE;
    if (!asteroid_gfx_mat4_multiply(&identity, &translated, &product) ||
        product.m[0][3] != translated.m[0][3] ||
        product.m[1][3] != translated.m[1][3] ||
        product.m[2][3] != translated.m[2][3] ||
        !asteroid_gfx_mat4_transform_point(&product, &a, &result) ||
        result.x != 4 * ASTEROID_GFX_FIXED_ONE ||
        result.y != 0 || result.z != 4 * ASTEROID_GFX_FIXED_ONE)
        return false;

    translated.m[3][3] = 0;
    return !asteroid_gfx_mat4_transform_point(&translated, &a, &result);
}

typedef struct {
    uint32_t calls;
    uint32_t layer_id;
    asteroid_pointer_event_t event;
} compositor_pointer_test_capture_t;

static void compositor_pointer_test_handler(uint32_t layer_id,
                                             const asteroid_pointer_event_t *event,
                                             void *context) {
    compositor_pointer_test_capture_t *capture = context;
    if (capture == NULL || event == NULL) return;
    ++capture->calls;
    capture->layer_id = layer_id;
    capture->event = *event;
}

static bool compositor_pointer_self_test(void) {
    static const uint32_t base_pixels[16] = {0};
    static const uint32_t overlay_pixel[1] = {0xFFFFFFFFU};
    asteroid_ui_surface_t base = {base_pixels, 4U, 4U, 4U};
    asteroid_ui_surface_t overlay = {overlay_pixel, 1U, 1U, 1U};
    asteroid_compositor_t compositor;
    compositor_pointer_test_capture_t capture = {0};
    asteroid_pointer_event_t event = {1, 1, 0, 0, 1};

    if (!asteroid_compositor_init(&compositor) ||
        !asteroid_compositor_add_layer(&compositor, 1U, &base, 0, 0) ||
        !asteroid_compositor_add_layer(&compositor, 2U, &overlay, 1, 1) ||
        !asteroid_compositor_set_pointer_handler(
            &compositor, 2U, compositor_pointer_test_handler, &capture) ||
        asteroid_compositor_hit_test(&compositor, 1, 1) != 2U ||
        !asteroid_compositor_dispatch_pointer(&compositor, &event) ||
        capture.calls != 1U || capture.layer_id != 2U ||
        capture.event.x != 0 || capture.event.y != 0 ||
        asteroid_compositor_focused_layer(&compositor) != 2U)
        return false;

    if (!asteroid_compositor_set_layer_visible(&compositor, 2U, false) ||
        asteroid_compositor_focused_layer(&compositor) != 0U ||
        asteroid_compositor_hit_test(&compositor, 1, 1) != 1U)
        return false;

    if (asteroid_compositor_dispatch_pointer(&compositor, &event) ||
        asteroid_compositor_focused_layer(&compositor) != 1U ||
        capture.calls != 1U)
        return false;

    return asteroid_compositor_remove_layer(&compositor, 2U) &&
           asteroid_compositor_remove_layer(&compositor, 1U) &&
           asteroid_compositor_focused_layer(&compositor) == 0U;
}

static asteroid_framebuffer_t boot_framebuffer;

typedef struct {
    uint32_t width;
    uint32_t height;
} mouse_driver_context_t;

typedef struct {
    asteroid_framebuffer_t *target;
    const struct limine_framebuffer *source;
} framebuffer_driver_context_t;

typedef struct {
    asteroid_pci_device_t device;
    asteroid_pci_bar_t bar;
} e1000_driver_context_t;

static uint32_t driver_timer_frequency = ASTEROID_TIMER_HZ;
static mouse_driver_context_t mouse_driver_context;
static framebuffer_driver_context_t framebuffer_driver_context;
static e1000_driver_context_t e1000_driver_context;
static asteroid_driver_resource_t e1000_driver_resources[1];

static const asteroid_driver_resource_t timer_driver_resources[] = {
    { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x40U, 4U, 0U },
    { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x20U, 2U, ASTEROID_DRIVER_RESOURCE_SHARED },
    { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0xA0U, 2U, ASTEROID_DRIVER_RESOURCE_SHARED },
    { ASTEROID_DRIVER_RESOURCE_IRQ, 0U, 1U, 0U }
};

static const asteroid_driver_resource_t keyboard_driver_resources[] = {
    { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x60U, 1U, ASTEROID_DRIVER_RESOURCE_SHARED },
    { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x64U, 1U, ASTEROID_DRIVER_RESOURCE_SHARED },
    { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x20U, 2U, ASTEROID_DRIVER_RESOURCE_SHARED },
    { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0xA0U, 2U, ASTEROID_DRIVER_RESOURCE_SHARED },
    { ASTEROID_DRIVER_RESOURCE_IRQ, 1U, 1U, 0U }
};

static const asteroid_driver_resource_t mouse_driver_resources[] = {
    { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x60U, 1U, ASTEROID_DRIVER_RESOURCE_SHARED },
    { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x64U, 1U, ASTEROID_DRIVER_RESOURCE_SHARED },
    { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x20U, 2U, ASTEROID_DRIVER_RESOURCE_SHARED },
    { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0xA0U, 2U, ASTEROID_DRIVER_RESOURCE_SHARED },
    { ASTEROID_DRIVER_RESOURCE_IRQ, 12U, 1U, 0U }
};

static const asteroid_driver_resource_t ata_driver_resources[] = {
    { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x1F0U, 8U, 0U },
    { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x3F6U, 1U, 0U }
};

static const asteroid_driver_resource_t pci_driver_resources[] = {
    { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0xCF8U, 8U, 0U }
};

static bool pci_driver_initialize(void *context) {
    (void)context;
    return asteroid_pci_init() && asteroid_pci_scan() &&
           asteroid_pci_device_count() != 0U;
}

static bool timer_driver_initialize(void *context) {
    uint32_t *frequency = (uint32_t *)context;
    if (frequency == NULL || *frequency == 0U || *frequency > 1193182U)
        return false;
    asteroid_timer_init(*frequency);
    return true;
}

static void timer_driver_shutdown(void *context) {
    (void)context;
    asteroid_timer_shutdown();
}

static bool keyboard_driver_initialize(void *context) {
    (void)context;
    return asteroid_keyboard_init();
}

static void keyboard_driver_shutdown(void *context) {
    (void)context;
    asteroid_keyboard_shutdown();
}

static bool mouse_driver_initialize(void *context) {
    mouse_driver_context_t *settings = (mouse_driver_context_t *)context;
    return settings != NULL &&
           asteroid_mouse_init(settings->width, settings->height);
}

static void mouse_driver_shutdown(void *context) {
    (void)context;
    asteroid_mouse_shutdown();
}

static bool ata_driver_initialize(void *context) {
    return asteroid_ata_primary_master_init((asteroid_block_device_t *)context);
}

static void ata_driver_shutdown(void *context) {
    asteroid_ata_primary_master_shutdown((asteroid_block_device_t *)context);
}

static bool e1000_driver_initialize(void *context) {
    e1000_driver_context_t *settings = (e1000_driver_context_t *)context;
    return settings != NULL &&
           asteroid_e1000_init(&settings->device, &settings->bar);
}

static void e1000_driver_shutdown(void *context) {
    (void)context;
    asteroid_e1000_shutdown();
}

static bool framebuffer_driver_initialize(void *context) {
    framebuffer_driver_context_t *settings =
        (framebuffer_driver_context_t *)context;
    return settings != NULL && settings->target != NULL &&
           asteroid_framebuffer_init(settings->target, settings->source);
}

static void framebuffer_driver_shutdown(void *context) {
    framebuffer_driver_context_t *settings =
        (framebuffer_driver_context_t *)context;
    if (settings != NULL && settings->target != NULL) {
        settings->target->initialized = false;
        settings->target->address = NULL;
    }
}

void kmain(void) {
    serial_init();
    asteroid_serial_write("\r\nASTEROID OS: Limine handoff reached.\r\n");

    if (!LIMINE_BASE_REVISION_SUPPORTED(base_revision)) {
        asteroid_serial_write("ASTEROID OS: unsupported Limine base revision.\r\n");
        halt_forever();
    }
    if (entropy_request.response != NULL &&
        entropy_request.response->values != NULL &&
        asteroid_random_init_boot(entropy_request.response->values,
                                  entropy_request.response->value_count)) {
        asteroid_serial_write("ASTEROID OS: RNG_BOOT_SEED_READY\r\n");
        if (!asteroid_random_reseed_boot()) {
            asteroid_serial_write("ASTEROID OS: RNG_RUNTIME_RESEED_FAILED\r\n");
            halt_forever();
        }
        asteroid_serial_write("ASTEROID OS: RNG_RUNTIME_RESEED_OK\r\n");
    } else {
        asteroid_serial_write("ASTEROID OS: RNG_BOOT_SEED_UNAVAILABLE\r\n");
    }

    asteroid_gdt_init();
    uint16_t loaded_tss_selector = 0;
    __asm__ volatile ("str %0" : "=r"(loaded_tss_selector));
    if (loaded_tss_selector != ASTEROID_TSS_SELECTOR) {
        asteroid_serial_write("ASTEROID OS: TSS_SELECTOR_VERIFY_FAILED\r\n");
        halt_forever();
    }
    asteroid_idt_init();
    if (!asteroid_fpu_init()) {
        asteroid_serial_write("ASTEROID OS: FPU_INIT_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: FPU_FXSAVE_SSE2_INIT_OK\r\n");
    asteroid_serial_write("ASTEROID OS: GDT_INIT_OK\r\n");
    asteroid_serial_write("ASTEROID OS: TSS_LOAD_OK\r\n");
    asteroid_serial_write("ASTEROID OS: IDT_INIT_OK\r\n");

    if (memmap_request.response == NULL || hhdm_request.response == NULL) {
        asteroid_serial_write("ASTEROID OS: PMM_BOOT_INFO_MISSING\r\n");
        halt_forever();
    }
    if (!asteroid_pmm_init(memmap_request.response, hhdm_request.response->offset)) {
        asteroid_serial_write("ASTEROID OS: PMM_INIT_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PMM_INIT_OK\r\n");

    void *test_page_a = asteroid_pmm_alloc_page();
    void *test_page_b = asteroid_pmm_alloc_page();
    uint64_t test_physical_a = 0U, test_physical_b = 0U;
    if (test_page_a == NULL || test_page_b == NULL || test_page_a == test_page_b ||
        (((uintptr_t)test_page_a & (ASTEROID_PAGE_SIZE - 1)) != 0) ||
        (((uintptr_t)test_page_b & (ASTEROID_PAGE_SIZE - 1)) != 0) ||
        !asteroid_pmm_virtual_to_physical(test_page_a, &test_physical_a) ||
        !asteroid_pmm_virtual_to_physical(test_page_b, &test_physical_b) ||
        test_physical_a == test_physical_b ||
        (test_physical_a & (ASTEROID_PAGE_SIZE - 1)) != 0U ||
        (test_physical_b & (ASTEROID_PAGE_SIZE - 1)) != 0U ||
        asteroid_pmm_virtual_to_physical(NULL, &test_physical_a) ||
        !asteroid_pmm_free_page(test_page_a) ||
        !asteroid_pmm_free_page(test_page_b)) {
        asteroid_serial_write("ASTEROID OS: PMM_ALLOC_FREE_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PMM_ALLOC_FREE_OK\r\n");
    asteroid_serial_write("ASTEROID OS: PMM_VIRT_TO_PHYS_OK\r\n");

    if (!asteroid_vmm_init(hhdm_request.response->offset)) {
        asteroid_serial_write("ASTEROID OS: VMM_INIT_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: VMM_INIT_OK\r\n");

    if (!asteroid_address_space_init(hhdm_request.response->offset)) {
        asteroid_serial_write("ASTEROID OS: ADDRESS_SPACE_INIT_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: ADDRESS_SPACE_INIT_OK\r\n");

    if (!asteroid_address_space_test_user_read_protection()) {
        asteroid_serial_write("ASTEROID OS: USER_READ_PERMISSION_TEST_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: USER_READ_SUPERVISOR_DENIED_OK\r\n");

    const uint64_t test_virtual_address = 0x0000400000000000ULL;
    void *vmm_test_page = asteroid_pmm_alloc_page();
    if (vmm_test_page == NULL) {
        asteroid_serial_write("ASTEROID OS: VMM_TEST_ALLOC_FAILED\r\n");
        halt_forever();
    }
    uint64_t vmm_test_physical =
        (uint64_t)(uintptr_t)vmm_test_page - hhdm_request.response->offset;

    if (!asteroid_vmm_map_page(test_virtual_address, vmm_test_physical,
                               ASTEROID_VMM_WRITABLE)) {
        asteroid_serial_write("ASTEROID OS: VMM_MAP_FAILED\r\n");
        halt_forever();
    }

    volatile uint64_t *mapped_test = (volatile uint64_t *)(uintptr_t)test_virtual_address;
    *mapped_test = 0x41535445524F4944ULL;

    if (*mapped_test != 0x41535445524F4944ULL ||
        asteroid_vmm_translate(test_virtual_address) != vmm_test_physical) {
        asteroid_serial_write("ASTEROID OS: VMM_TRANSLATE_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: VMM_MAP_TRANSLATE_OK\r\n");

    if (!asteroid_vmm_unmap_page(test_virtual_address) ||
        asteroid_vmm_translate(test_virtual_address) != 0 ||
        !asteroid_pmm_free_page(vmm_test_page)) {
        asteroid_serial_write("ASTEROID OS: VMM_UNMAP_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: VMM_UNMAP_OK\r\n");

    const uint64_t user_test_address = 0x0000000000400000ULL;
    void *user_test_page = asteroid_pmm_alloc_page();
    if (user_test_page == NULL) {
        asteroid_serial_write("ASTEROID OS: USER_PAGE_ALLOC_FAILED\r\n");
        halt_forever();
    }
    uint64_t user_test_physical =
        (uint64_t)(uintptr_t)user_test_page - hhdm_request.response->offset;
    if (!asteroid_vmm_map_page(user_test_address, user_test_physical,
                               ASTEROID_VMM_USER | ASTEROID_VMM_WRITABLE) ||
        !asteroid_vmm_is_user_accessible(user_test_address) ||
        asteroid_vmm_translate(user_test_address) != user_test_physical ||
        !asteroid_vmm_unmap_page(user_test_address) ||
        asteroid_vmm_is_user_accessible(user_test_address) ||
        !asteroid_pmm_free_page(user_test_page)) {
        asteroid_serial_write("ASTEROID OS: USER_PAGE_PERMISSION_TEST_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: USER_PAGE_PERMISSION_TEST_OK\r\n");
    /* Two address spaces map one virtual address to distinct physical pages. */
    static asteroid_address_space_t address_space_a = {0};
    static asteroid_address_space_t address_space_b = {0};
    const uint64_t isolation_test_va = 0x00600000ULL;
    void *isolation_page_a = asteroid_pmm_alloc_page();
    void *isolation_page_b = asteroid_pmm_alloc_page();
    if (isolation_page_a == NULL || isolation_page_b == NULL ||
        isolation_page_a == isolation_page_b) {
        asteroid_serial_write("ASTEROID OS: ADDRESS_SPACE_PAGE_ALLOC_FAILED\r\n");
        halt_forever();
    }
    ((volatile uint64_t *)isolation_page_a)[0] = 0;
    ((volatile uint64_t *)isolation_page_b)[0] = 0;
    uint64_t isolation_phys_a =
        (uint64_t)(uintptr_t)isolation_page_a - hhdm_request.response->offset;
    uint64_t isolation_phys_b =
        (uint64_t)(uintptr_t)isolation_page_b - hhdm_request.response->offset;
    if (!asteroid_address_space_create(&address_space_a) ||
        !asteroid_address_space_create(&address_space_b) ||
        !asteroid_address_space_map_page(&address_space_a, isolation_test_va,
            isolation_phys_a, ASTEROID_VMM_USER | ASTEROID_VMM_WRITABLE) ||
        !asteroid_address_space_map_page(&address_space_b, isolation_test_va,
            isolation_phys_b, ASTEROID_VMM_USER | ASTEROID_VMM_WRITABLE) ||
        asteroid_address_space_translate(&address_space_a, isolation_test_va) != isolation_phys_a ||
        asteroid_address_space_translate(&address_space_b, isolation_test_va) != isolation_phys_b ||
        isolation_phys_a == isolation_phys_b ||
        !asteroid_address_space_is_user_accessible(&address_space_a, isolation_test_va) ||
        !asteroid_address_space_is_user_accessible(&address_space_b, isolation_test_va)) {
        asteroid_serial_write("ASTEROID OS: ADDRESS_SPACE_MAP_TEST_FAILED\r\n");
        halt_forever();
    }
    if (!asteroid_address_space_switch(&address_space_a)) {
        asteroid_serial_write("ASTEROID OS: ADDRESS_SPACE_SWITCH_A_FAILED\r\n");
        halt_forever();
    }
    volatile uint64_t *isolated_value =
        (volatile uint64_t *)(uintptr_t)isolation_test_va;
    *isolated_value = 0xA57E201DA57E201DULL;
    if (*isolated_value != 0xA57E201DA57E201DULL) {
        asteroid_serial_write("ASTEROID OS: ADDRESS_SPACE_WRITE_A_FAILED\r\n");
        halt_forever();
    }
    if (!asteroid_address_space_switch(&address_space_b)) {
        asteroid_serial_write("ASTEROID OS: ADDRESS_SPACE_SWITCH_B_FAILED\r\n");
        halt_forever();
    }
    if (*isolated_value != 0) {
        asteroid_serial_write("ASTEROID OS: ADDRESS_SPACE_LEAK_TO_B\r\n");
        halt_forever();
    }
    *isolated_value = 0xB57E201DB57E201DULL;
    if (!asteroid_address_space_switch(&address_space_a) ||
        *isolated_value != 0xA57E201DA57E201DULL) {
        asteroid_serial_write("ASTEROID OS: ADDRESS_SPACE_LEAK_TO_A\r\n");
        halt_forever();
    }
    if (!asteroid_address_space_switch_kernel()) {
        asteroid_serial_write("ASTEROID OS: ADDRESS_SPACE_KERNEL_RESTORE_FAILED\r\n");
        halt_forever();
    }
    if (!asteroid_address_space_destroy(&address_space_a, true) ||
        !asteroid_address_space_destroy(&address_space_b, true)) {
        asteroid_serial_write("ASTEROID OS: ADDRESS_SPACE_DESTROY_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: ADDRESS_SPACE_ISOLATION_OK\r\n");


    if (!asteroid_heap_init()) {
        asteroid_serial_write("ASTEROID OS: HEAP_INIT_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: HEAP_INIT_OK\r\n");

    if (module_request.response == NULL ||
        module_request.response->module_count == 0 ||
        module_request.response->modules == NULL ||
        module_request.response->modules[0] == NULL ||
        module_request.response->modules[0]->address == NULL ||
        module_request.response->modules[0]->size == 0) {
        asteroid_serial_write("ASTEROID OS: INITRAMFS_MODULE_MISSING\r\n");
        halt_forever();
    }
    struct limine_file *initramfs = module_request.response->modules[0];
    asteroid_block_device_t initramfs_device;
    if (!asteroid_ramdisk_init(&initramfs_device, initramfs->address,
                               (size_t)initramfs->size)) {
        asteroid_serial_write("ASTEROID OS: RAMDISK_INIT_FAILED\r\n");
        halt_forever();
    }
    if (!asteroid_vfs_mount_tar(&initramfs_device) ||
        !asteroid_vfs_is_mounted()) {
        asteroid_serial_write("ASTEROID OS: INITRAMFS_MOUNT_ERROR=");
        serial_write_u32(asteroid_vfs_mount_error());
        asteroid_serial_write("\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: RAMDISK_BLOCK_DEVICE_OK\r\n");
    asteroid_vfs_stat_t release_stat;
    char release_text[256];
    size_t release_read = 0;
    if (!asteroid_vfs_stat("/etc/asteroid-release", &release_stat) ||
        release_stat.type != ASTEROID_VFS_REGULAR ||
        !asteroid_vfs_read_all("/etc/asteroid-release", release_text,
                               sizeof(release_text) - 1U, &release_read) ||
        release_read == 0 ||
        !asteroid_vfs_stat("/etc", &release_stat) ||
        release_stat.type != ASTEROID_VFS_DIRECTORY) {
        asteroid_serial_write("ASTEROID OS: VFS_READ_STAT_FAILED\r\n");
        halt_forever();
    }
    release_text[release_read] = '\0';
    if (release_text[0] != 'A' || release_text[1] != 'S') {
        asteroid_serial_write("ASTEROID OS: VFS_CONTENT_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: VFS_MOUNT_READ_STAT_OK\r\n");
    asteroid_vfs_stat_t large_file_stat;
    uint8_t large_file_tail[16];
    size_t large_file_read = 0U;
    if (!asteroid_vfs_stat("/etc/vfs-large-probe.bin", &large_file_stat) ||
        large_file_stat.type != ASTEROID_VFS_REGULAR ||
        large_file_stat.size != 8192U ||
        !asteroid_vfs_read("/etc/vfs-large-probe.bin", 8176U,
                           large_file_tail, sizeof(large_file_tail),
                           &large_file_read) ||
        large_file_read != sizeof(large_file_tail)) {
        asteroid_serial_write("ASTEROID OS: VFS_LARGE_FILE_ZERO_COPY_FAILED\r\n");
        halt_forever();
    }
    for (size_t i = 0; i < sizeof(large_file_tail); ++i) {
        if (large_file_tail[i] != 0U) {
            asteroid_serial_write("ASTEROID OS: VFS_LARGE_FILE_ZERO_COPY_FAILED\r\n");
            halt_forever();
        }
    }
    asteroid_serial_write("ASTEROID OS: VFS_LARGE_FILE_ZERO_COPY_OK\r\n");
    asteroid_vfs_dirent_t etc_entries[8];
    size_t etc_count = asteroid_vfs_list("/etc", etc_entries, 8);
    if (etc_count < 2U) {
        asteroid_serial_write("ASTEROID OS: VFS_DIRECTORY_LIST_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: VFS_DIRECTORY_LIST_OK\r\n");
    uint8_t block_probe[ASTEROID_BLOCK_SECTOR_SIZE];
    if (initramfs_device.read_sectors(&initramfs_device,
            initramfs_device.sector_count, 1, block_probe)) {
        asteroid_serial_write("ASTEROID OS: RAMDISK_BOUNDS_FAILED\r\n");
        halt_forever();
    }
    size_t partial_read = 0;
    char partial_text[8];
    if (!asteroid_vfs_read("/etc/asteroid-release", 0, partial_text,
                           sizeof(partial_text), &partial_read) ||
        partial_read != sizeof(partial_text) ||
        partial_text[0] != 'A' || partial_text[1] != 'S' ||
        asteroid_vfs_stat("/etc/../etc/asteroid-release", &release_stat) ||
        asteroid_vfs_stat("/not-present", &release_stat)) {
        asteroid_serial_write("ASTEROID OS: VFS_PATH_OR_BOUNDS_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: RAMDISK_BOUNDS_OK\r\n");
    asteroid_serial_write("ASTEROID OS: VFS_PATH_REJECTION_OK\r\n");
    asteroid_vfs_dirent_t root_entries[8];
    if (asteroid_vfs_list("/", root_entries, 8) < 2U) {
        asteroid_serial_write("ASTEROID OS: VFS_ROOT_LIST_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: VFS_ROOT_LIST_OK\r\n");
    if (!asteroid_driver_manager_init()) {
        asteroid_serial_write("ASTEROID OS: DRIVER_MANAGER_INIT_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: DRIVER_MANAGER_INIT_OK\r\n");

    asteroid_driver_descriptor_t pci_driver = {
        "pci-config-mechanism1", ASTEROID_DRIVER_CLASS_PLATFORM,
        pci_driver_resources, 1U, pci_driver_initialize, NULL, NULL
    };
    asteroid_driver_id_t pci_driver_id = ASTEROID_DRIVER_ID_INVALID;
    if (!asteroid_driver_register(&pci_driver, &pci_driver_id) ||
        !asteroid_driver_start(pci_driver_id)) {
        asteroid_serial_write("ASTEROID OS: PCI_BUS_SCAN_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PCI_BUS_SCAN_OK\r\n");

    bool e1000_driver_available = false;
    asteroid_driver_id_t e1000_driver_id = ASTEROID_DRIVER_ID_INVALID;
    if (asteroid_pci_find_device(0x8086U, 0x100EU, 0U,
                                 &e1000_driver_context.device)) {
        /* Bind only the supported endpoint class/header and a usable legacy
           interrupt line. The current driver polls and does not enable IRQs. */
        if (e1000_driver_context.device.class_code != 0x02U ||
            e1000_driver_context.device.subclass != 0x00U ||
            (e1000_driver_context.device.header_type & 0x7FU) != 0U ||
            (e1000_driver_context.device.interrupt_line != 0xFFU &&
             e1000_driver_context.device.interrupt_line >= 16U)) {
            asteroid_serial_write("ASTEROID OS: E1000_PCI_ID_VALIDATION_FAILED\r\n");
            halt_forever();
        }
        if (!asteroid_pci_probe_bar(&e1000_driver_context.device, 0U,
                                    &e1000_driver_context.bar) ||
            e1000_driver_context.bar.is_io ||
            e1000_driver_context.bar.size < 0x6000U ||
            e1000_driver_context.bar.size > 0x00100000U ||
            (e1000_driver_context.bar.base & (ASTEROID_PAGE_SIZE - 1U)) != 0U ||
            (e1000_driver_context.bar.size & (ASTEROID_PAGE_SIZE - 1U)) != 0U) {
            asteroid_serial_write("ASTEROID OS: E1000_BAR_VALIDATION_FAILED\r\n");
            halt_forever();
        }
        e1000_driver_resources[0].kind = ASTEROID_DRIVER_RESOURCE_MMIO;
        e1000_driver_resources[0].start = e1000_driver_context.bar.base;
        e1000_driver_resources[0].length = e1000_driver_context.bar.size;
        e1000_driver_resources[0].flags = 0U;
        asteroid_driver_descriptor_t e1000_driver = {
            "intel-e1000", ASTEROID_DRIVER_CLASS_NETWORK,
            e1000_driver_resources, 1U, e1000_driver_initialize,
            e1000_driver_shutdown, &e1000_driver_context
        };
        if (!asteroid_driver_register(&e1000_driver, &e1000_driver_id) ||
            !asteroid_driver_start(e1000_driver_id)) {
            asteroid_serial_write("ASTEROID OS: E1000_DRIVER_INIT_FAILED\r\n");
            halt_forever();
        }
        uint8_t mac[6];
        if (!asteroid_e1000_get_mac(mac)) {
            asteroid_serial_write("ASTEROID OS: E1000_MAC_READ_FAILED\r\n");
            halt_forever();
        }
        uint8_t test_frame[60] = {0};
        for (uint32_t i = 0; i < 6U; ++i) {
            test_frame[i] = 0xFFU;
            test_frame[6U + i] = mac[i];
        }
        test_frame[12] = 0x88U;
        test_frame[13] = 0xB5U;
        static const char test_payload[] = "ASTEROID-E1000-TX-SELFTEST";
        for (uint32_t i = 0; i < sizeof(test_payload) - 1U; ++i)
            test_frame[14U + i] = (uint8_t)test_payload[i];
        if (!asteroid_e1000_transmit(test_frame, sizeof(test_frame))) {
            asteroid_serial_write("ASTEROID OS: E1000_TX_SELF_TEST_FAILED\r\n");
            halt_forever();
        }
        /* Verify stop/start tears down DMA and MMIO before reinitializing. */
        uint8_t restart_mac[6];
        if (!asteroid_driver_stop(e1000_driver_id) ||
            !asteroid_driver_start(e1000_driver_id) ||
            !asteroid_e1000_get_mac(restart_mac) ||
            !asteroid_e1000_transmit(test_frame, sizeof(test_frame))) {
            asteroid_serial_write("ASTEROID OS: E1000_LIFECYCLE_RESTART_FAILED\r\n");
            halt_forever();
        }
        for (uint32_t i = 0; i < 6U; ++i) {
            if (restart_mac[i] != mac[i]) {
                asteroid_serial_write("ASTEROID OS: E1000_LIFECYCLE_IDENTITY_FAILED\r\n");
                halt_forever();
            }
        }
        e1000_driver_available = true;
        asteroid_serial_write("ASTEROID OS: E1000_LIFECYCLE_RESTART_OK\r\n");
        asteroid_serial_write("ASTEROID OS: E1000_DRIVER_INIT_OK\r\n");
        asteroid_serial_write("ASTEROID OS: E1000_TX_SELF_TEST_OK\r\n");
        asteroid_serial_write(asteroid_e1000_link_up()
            ? "ASTEROID OS: E1000_LINK_UP_OK\r\n"
            : "ASTEROID OS: E1000_LINK_DOWN_OK\r\n");
    } else {
        asteroid_serial_write("ASTEROID OS: E1000_NOT_PRESENT_OK\r\n");
    }

    /* Keep the boot initramfs read-only; use a separate writable disk for
       persistent settings, saves, and installed applications. */
    asteroid_block_device_t persistent_disk = {0};
    asteroid_driver_descriptor_t ata_driver = {
        "ata-primary-master", ASTEROID_DRIVER_CLASS_BLOCK,
        ata_driver_resources, 2U, ata_driver_initialize,
        ata_driver_shutdown, &persistent_disk
    };
    asteroid_driver_id_t ata_driver_id = ASTEROID_DRIVER_ID_INVALID;
    bool persistent_storage_available =
        asteroid_driver_register(&ata_driver, &ata_driver_id) &&
        asteroid_driver_start(ata_driver_id);
    if (!persistent_storage_available) {
        /* Persistent data storage is optional: the read-only initramfs must
           still boot on systems without a legacy ATA primary-master device. */
        asteroid_serial_write("ASTEROID OS: PERSISTFS_UNAVAILABLE_READ_ONLY_BOOT_OK\r\n");
    } else {
        asteroid_serial_write("ASTEROID OS: ATA_PIO_BLOCK_DEVICE_OK\r\n");
    }
    if (persistent_storage_available) {
    bool persistent_was_formatted = !asteroid_persistfs_mount(&persistent_disk);
    if (persistent_was_formatted) {
        if (!asteroid_persistfs_format(&persistent_disk) ||
            !asteroid_persistfs_is_mounted()) {
            asteroid_serial_write("ASTEROID OS: PERSISTFS_FORMAT_FAILED_ERROR=");
            serial_write_u32(asteroid_persistfs_last_error());
            asteroid_serial_write("\r\n");
            halt_forever();
        }
        asteroid_serial_write("ASTEROID OS: PERSISTFS_FORMAT_OK\r\n");
    }
    static const char persistence_payload[] = "ASTEROID-PERSISTENCE-CHECK-v1";
    char persistence_readback[sizeof(persistence_payload)];
    size_t persistence_bytes = 0;
    if (persistent_was_formatted) {
        if (!asteroid_persistfs_write("/system-smoke.txt", persistence_payload,
                                       sizeof(persistence_payload)) ||
            !asteroid_persistfs_read("/system-smoke.txt", 0, persistence_readback,
                                     sizeof(persistence_readback), &persistence_bytes) ||
            persistence_bytes != sizeof(persistence_payload)) {
            asteroid_serial_write("ASTEROID OS: PERSISTFS_WRITE_READ_FAILED\r\n");
            halt_forever();
        }
        asteroid_serial_write("ASTEROID OS: PERSISTFS_FORMAT_WRITE_OK\r\n");
    } else {
        if (!asteroid_persistfs_read("/system-smoke.txt", 0, persistence_readback,
                                     sizeof(persistence_readback), &persistence_bytes) ||
            persistence_bytes != sizeof(persistence_payload)) {
            asteroid_serial_write("ASTEROID OS: PERSISTFS_PERSISTENCE_READ_FAILED\r\n");
            halt_forever();
        }
        asteroid_serial_write("ASTEROID OS: PERSISTFS_REBOOT_READ_OK\r\n");
    }
    for (size_t i = 0; i < sizeof(persistence_payload); i++) {
        if (persistence_readback[i] != persistence_payload[i]) {
            asteroid_serial_write("ASTEROID OS: PERSISTFS_DATA_MISMATCH\r\n");
            halt_forever();
        }
    }
    if (asteroid_persistfs_write("/../escape", persistence_payload,
                                 sizeof(persistence_payload))) {
        asteroid_serial_write("ASTEROID OS: PERSISTFS_PATH_GUARD_FAILED\r\n");
        halt_forever();
    }
    if (asteroid_persistfs_read("/system-smoke.txt", UINT64_MAX,
                                persistence_readback, sizeof(persistence_readback),
                                &persistence_bytes)) {
        asteroid_serial_write("ASTEROID OS: PERSISTFS_OFFSET_GUARD_FAILED\r\n");
        halt_forever();
    }
    if (!asteroid_persistfs_write("/replace.txt", "old", 3U)) {
        asteroid_serial_write("ASTEROID OS: PERSISTFS_CREATE_FAILED\r\n");
        halt_forever();
    }
    /* Re-open through a fault-injection block wrapper. Fail the metadata-table
       write after the new payload has reached disk. The old committed entry
       must remain visible in RAM and after remount from the physical device. */
    asteroid_block_device_t fault_disk = persistent_disk;
    fault_disk.context = &persistent_disk;
    fault_disk.read_sectors = persistfs_test_read;
    fault_disk.write_sectors = persistfs_test_write;
    fault_disk.flush = persistfs_test_flush;
    if (!asteroid_persistfs_mount(&fault_disk)) {
        asteroid_serial_write("ASTEROID OS: PERSISTFS_FAULT_TEST_MOUNT_FAILED\r\n");
        halt_forever();
    }
    persistfs_test_fail_metadata_write = true;
    if (asteroid_persistfs_write("/replace.txt", "bad", 3U) ||
        persistfs_test_fail_metadata_write) {
        asteroid_serial_write("ASTEROID OS: PERSISTFS_FAULT_INJECTION_FAILED\r\n");
        halt_forever();
    }
    if (!asteroid_persistfs_read("/replace.txt", 0, persistence_readback,
                                 sizeof(persistence_readback), &persistence_bytes) ||
        persistence_bytes != 3U || persistence_readback[0] != 'o' ||
        persistence_readback[1] != 'l' || persistence_readback[2] != 'd') {
        asteroid_serial_write("ASTEROID OS: PERSISTFS_ROLLBACK_MEMORY_FAILED\r\n");
        halt_forever();
    }
    if (!asteroid_persistfs_mount(&persistent_disk) ||
        !asteroid_persistfs_read("/replace.txt", 0, persistence_readback,
                                 sizeof(persistence_readback), &persistence_bytes) ||
        persistence_bytes != 3U || persistence_readback[0] != 'o' ||
        persistence_readback[1] != 'l' || persistence_readback[2] != 'd') {
        asteroid_serial_write("ASTEROID OS: PERSISTFS_ROLLBACK_DISK_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PERSISTFS_FAILED_REPLACE_ROLLBACK_OK\r\n");

    if (!asteroid_persistfs_write("/replace.txt", "replacement", 11U)) {
        asteroid_serial_write("ASTEROID OS: PERSISTFS_REPLACE_FAILED\r\n");
        halt_forever();
    }
    if (!asteroid_persistfs_read("/replace.txt", 0, persistence_readback,
                                 sizeof(persistence_readback), &persistence_bytes) ||
        persistence_bytes != 11U) {
        asteroid_serial_write("ASTEROID OS: PERSISTFS_REPLACE_READ_FAILED\r\n");
        halt_forever();
    }
    static const char replacement_payload[] = "replacement";
    for (size_t i = 0; i < sizeof(replacement_payload) - 1U; i++) {
        if (persistence_readback[i] != replacement_payload[i]) {
            asteroid_serial_write("ASTEROID OS: PERSISTFS_REPLACE_DATA_FAILED\r\n");
            halt_forever();
        }
    }
    if (!asteroid_persistfs_delete("/replace.txt")) {
        asteroid_serial_write("ASTEROID OS: PERSISTFS_DELETE_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PERSISTFS_BOUNDS_REPLACE_DELETE_OK\r\n");
    static const char vfs_payload[] = "persistent-vfs-ok";
    static char vfs_readback[sizeof(vfs_payload)];
    size_t vfs_read = 0;
    asteroid_vfs_stat_t vfs_status;
    static asteroid_vfs_dirent_t data_entries[8];
    bool found_vfs_file = false;
    if (!asteroid_vfs_write("/data/vfs-smoke.txt", vfs_payload,
                            sizeof(vfs_payload) - 1U) ||
        !asteroid_vfs_stat("/data/vfs-smoke.txt", &vfs_status) ||
        vfs_status.type != ASTEROID_VFS_REGULAR ||
        vfs_status.size != sizeof(vfs_payload) - 1U ||
        !asteroid_vfs_read_all("/data/vfs-smoke.txt", vfs_readback,
                               sizeof(vfs_readback), &vfs_read) ||
        vfs_read != sizeof(vfs_payload) - 1U) {
        asteroid_serial_write("ASTEROID OS: PERSISTFS_VFS_WRITE_READ_FAILED\r\n");
        halt_forever();
    }
    for (size_t i = 0; i < sizeof(vfs_payload) - 1U; i++) {
        if (vfs_readback[i] != vfs_payload[i]) {
            asteroid_serial_write("ASTEROID OS: PERSISTFS_VFS_CONTENT_FAILED\r\n");
            halt_forever();
        }
    }
    size_t data_count = asteroid_vfs_list("/data", data_entries, 8U);
    if (data_count == 0) {
        asteroid_serial_write("ASTEROID OS: PERSISTFS_VFS_LIST_FAILED\r\n");
        halt_forever();
    }
    for (size_t i = 0; i < data_count; i++) {
        if (data_entries[i].name[0] == 'v' &&
            data_entries[i].name[1] == 'f' &&
            data_entries[i].name[2] == 's' &&
            data_entries[i].name[3] == '-') found_vfs_file = true;
    }
    if (!found_vfs_file || !asteroid_vfs_delete("/data/vfs-smoke.txt") ||
        asteroid_vfs_stat("/data/vfs-smoke.txt", &vfs_status)) {
        asteroid_serial_write("ASTEROID OS: PERSISTFS_VFS_DELETE_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PERSISTFS_VFS_INTEGRATION_OK\r\n");
    } /* persistent_storage_available */



    void *heap_a = asteroid_kmalloc(64);
    void *heap_b = asteroid_kmalloc(128);
    void *heap_c = asteroid_kmalloc(256);
    if (heap_a == NULL || heap_b == NULL || heap_c == NULL ||
        ((uintptr_t)heap_a & 15U) != 0 ||
        ((uintptr_t)heap_b & 15U) != 0 ||
        ((uintptr_t)heap_c & 15U) != 0) {
        asteroid_serial_write("ASTEROID OS: HEAP_BASIC_ALLOC_FAILED\r\n");
        halt_forever();
    }

    ((volatile uint8_t *)heap_a)[0] = 0xA1;
    ((volatile uint8_t *)heap_b)[127] = 0xB2;
    ((volatile uint8_t *)heap_c)[255] = 0xC3;
    if (((volatile uint8_t *)heap_a)[0] != 0xA1 ||
        ((volatile uint8_t *)heap_b)[127] != 0xB2 ||
        ((volatile uint8_t *)heap_c)[255] != 0xC3) {
        asteroid_serial_write("ASTEROID OS: HEAP_DATA_CHECK_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: HEAP_BASIC_ALLOC_OK\r\n");

    if (!asteroid_kfree(heap_b) || !asteroid_kfree(heap_a) ||
        !asteroid_kfree(heap_c) || asteroid_kfree(heap_c)) {
        asteroid_serial_write("ASTEROID OS: HEAP_FREE_COALESCE_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: HEAP_FREE_COALESCE_OK\r\n");

    uint64_t heap_baseline_arenas = asteroid_heap_arena_count();
    void *large_a = asteroid_kmalloc(3000);
    void *large_b = asteroid_kmalloc(3000);
    if (large_a == NULL || large_b == NULL ||
        asteroid_heap_arena_count() <= heap_baseline_arenas) {
        asteroid_serial_write("ASTEROID OS: HEAP_MULTI_ARENA_FAILED\r\n");
        halt_forever();
    }
    if (!asteroid_kfree(large_a) || !asteroid_kfree(large_b) ||
        asteroid_heap_arena_count() != heap_baseline_arenas) {
        asteroid_serial_write("ASTEROID OS: HEAP_ARENA_RECLAIM_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: HEAP_ARENA_RECLAIM_OK\r\n");

    asteroid_driver_descriptor_t timer_driver = {
        "pit-timer", ASTEROID_DRIVER_CLASS_TIMER,
        timer_driver_resources, 4U, timer_driver_initialize,
        timer_driver_shutdown, &driver_timer_frequency
    };
    asteroid_driver_id_t timer_driver_id = ASTEROID_DRIVER_ID_INVALID;
    if (!asteroid_driver_register(&timer_driver, &timer_driver_id) ||
        !asteroid_driver_start(timer_driver_id)) {
        asteroid_serial_write("ASTEROID OS: PIT_DRIVER_INIT_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PIT_TIMER_INIT_OK\r\n");

    asteroid_driver_descriptor_t keyboard_driver = {
        "ps2-keyboard", ASTEROID_DRIVER_CLASS_INPUT,
        keyboard_driver_resources, 5U, keyboard_driver_initialize,
        keyboard_driver_shutdown, NULL
    };
    asteroid_driver_id_t keyboard_driver_id = ASTEROID_DRIVER_ID_INVALID;
    if (!asteroid_driver_register(&keyboard_driver, &keyboard_driver_id) ||
        !asteroid_driver_start(keyboard_driver_id)) {
        asteroid_serial_write("ASTEROID OS: KEYBOARD_INIT_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: KEYBOARD_INIT_OK\r\n");
    uint32_t pointer_width = 1024U, pointer_height = 768U;
    if (framebuffer_request.response != NULL &&
        framebuffer_request.response->framebuffer_count > 0U &&
        framebuffer_request.response->framebuffers != NULL &&
        framebuffer_request.response->framebuffers[0] != NULL) {
        pointer_width = (uint32_t)framebuffer_request.response->framebuffers[0]->width;
        pointer_height = (uint32_t)framebuffer_request.response->framebuffers[0]->height;
    }
    mouse_driver_context.width = pointer_width;
    mouse_driver_context.height = pointer_height;
    asteroid_driver_descriptor_t mouse_driver = {
        "ps2-mouse", ASTEROID_DRIVER_CLASS_INPUT,
        mouse_driver_resources, 5U, mouse_driver_initialize,
        mouse_driver_shutdown, &mouse_driver_context
    };
    asteroid_driver_id_t mouse_driver_id = ASTEROID_DRIVER_ID_INVALID;
    if (asteroid_driver_register(&mouse_driver, &mouse_driver_id) &&
        asteroid_driver_start(mouse_driver_id))
        asteroid_serial_write("ASTEROID OS: PS2_MOUSE_INIT_OK\r\n");
    else
        asteroid_serial_write("ASTEROID OS: PS2_MOUSE_UNAVAILABLE_OK\r\n");

    if (!compositor_pointer_self_test()) {
        asteroid_serial_write("ASTEROID OS: COMPOSITOR_POINTER_ROUTING_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: COMPOSITOR_POINTER_ROUTING_OK\r\n");

    /* Isolate IDT/stub/dispatcher from physical PIT/PIC delivery. */
    uint64_t software_start = asteroid_timer_ticks();
    __asm__ volatile ("int $32" : : : "memory");
    if (asteroid_timer_ticks() != software_start + 1) {
        asteroid_serial_write("ASTEROID OS: SOFTWARE_INTERRUPT_TEST_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: SOFTWARE_INTERRUPT_DISPATCH_OK\r\n");

    /* Diagnose legacy PIC delivery while CPU interrupts remain disabled. */
    for (volatile uint32_t delay = 0; delay < 2000000U; delay++) {
        __asm__ volatile ("pause");
    }
    uint8_t pic_mask = inb(0x21U);
    outb(0x20U, 0x0AU);
    uint8_t pic_irr = inb(0x20U);
    outb(0x20U, 0x0BU);
    uint8_t pic_isr = inb(0x20U);
    if ((pic_mask & 0x01U) == 0U) {
        asteroid_serial_write("ASTEROID OS: PIC_IRQ0_UNMASKED\r\n");
    } else {
        asteroid_serial_write("ASTEROID OS: PIC_IRQ0_MASKED\r\n");
    }
    if ((pic_irr & 0x01U) != 0U) {
        asteroid_serial_write("ASTEROID OS: PIC_IRQ0_PENDING\r\n");
    } else {
        asteroid_serial_write("ASTEROID OS: PIC_IRQ0_NOT_PENDING\r\n");
    }
    if ((pic_isr & 0x01U) != 0U) {
        asteroid_serial_write("ASTEROID OS: PIC_IRQ0_IN_SERVICE\r\n");
    }

    __asm__ volatile ("sti");
    uint64_t timer_start = asteroid_timer_ticks();
    while (asteroid_timer_ticks() < timer_start + 5) {
        __asm__ volatile ("hlt");
    }
    __asm__ volatile ("cli");
    if (asteroid_timer_ticks() < timer_start + 5) {
        asteroid_serial_write("ASTEROID OS: PIT_TIMER_TEST_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PIT_TIMER_TICK_OK\r\n");

    if (!asteroid_scheduler_init()) {
        asteroid_serial_write("ASTEROID OS: SCHEDULER_INIT_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: SCHEDULER_INIT_OK\r\n");

    int fpu_task_a_id = asteroid_scheduler_create(fpu_test_task_a, NULL);
    int fpu_task_b_id = asteroid_scheduler_create(fpu_test_task_b, NULL);
    if (fpu_task_a_id < 0 || fpu_task_b_id < 0) {
        asteroid_serial_write("ASTEROID OS: FPU_CONTEXT_TASK_CREATE_FAILED\r\n");
        halt_forever();
    }
    while (fpu_test_a_done == 0U || fpu_test_b_done == 0U)
        __asm__ volatile ("sti; hlt; cli" : : : "memory");
    while (!asteroid_scheduler_task_is_terminated((uint32_t)fpu_task_a_id) ||
           !asteroid_scheduler_task_is_terminated((uint32_t)fpu_task_b_id))
        __asm__ volatile ("sti; hlt; cli" : : : "memory");
    if (fpu_test_failed != 0U) {
        asteroid_serial_write("ASTEROID OS: FPU_CONTEXT_SWITCH_FAILED\r\n");
        halt_forever();
    }
    if (!asteroid_scheduler_release_task((uint32_t)fpu_task_a_id) ||
        !asteroid_scheduler_release_task((uint32_t)fpu_task_b_id)) {
        asteroid_serial_write("ASTEROID OS: FPU_CONTEXT_TASK_REAP_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: FPU_CONTEXT_SWITCH_OK\r\n");

    if (!asteroid_process_init() || asteroid_process_current_pid() != 1U ||
        asteroid_process_count() != 1U) {
        asteroid_serial_write("ASTEROID OS: PROCESS_INIT_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PROCESS_INIT_OK\r\n");

    asteroid_syscall_init();
    uint64_t syscall_result;
    __asm__ volatile ("int $0x80" : "=a"(syscall_result) : "a"((uint64_t)ASTEROID_SYS_GETPID) : "memory", "cc");
    if (syscall_result != 1U) {
        asteroid_serial_write("ASTEROID OS: SYSCALL_GETPID_FAILED\r\n");
        halt_forever();
    }
    __asm__ volatile ("int $0x80" : "=a"(syscall_result) : "a"((uint64_t)ASTEROID_SYS_TICKS) : "memory", "cc");
    if (syscall_result != asteroid_timer_ticks()) {
        asteroid_serial_write("ASTEROID OS: SYSCALL_TICKS_FAILED\r\n");
        halt_forever();
    }
    __asm__ volatile ("int $0x80" : "=a"(syscall_result) : "a"((uint64_t)99U) : "memory", "cc");
    if ((int64_t)syscall_result != -38) {
        asteroid_serial_write("ASTEROID OS: SYSCALL_UNKNOWN_FAILED\r\n");
        halt_forever();
    }

    asteroid_serial_write("ASTEROID OS: SYSCALL_ABI_OK\r\n");

    const uint64_t user_code_va = 0x00400000ULL, user_stack_va = 0x00500000ULL;
    void *user_code_page = asteroid_pmm_alloc_page(), *user_stack_page = asteroid_pmm_alloc_page();
    static uint8_t ring3_kernel_stack[16U * 1024U] __attribute__((aligned(16)));
    static const uint8_t user_program[] = {
        0xB8,0,0,0,0,0xCD,0x80, 0xB8,2,0,0,0,0x31,0xFF,0xCD,0x80, 0x0F,0x0B
    };
    if (!user_code_page || !user_stack_page) { asteroid_serial_write("ASTEROID OS: RING3_ALLOC_FAILED\r\n"); halt_forever(); }
    uint64_t code_phys=(uint64_t)(uintptr_t)user_code_page-hhdm_request.response->offset;
    uint64_t stack_phys=(uint64_t)(uintptr_t)user_stack_page-hhdm_request.response->offset;
    if (!asteroid_vmm_map_page(user_code_va,code_phys,ASTEROID_VMM_USER|ASTEROID_VMM_WRITABLE) ||
        !asteroid_vmm_map_page(user_stack_va,stack_phys,ASTEROID_VMM_USER|ASTEROID_VMM_WRITABLE)) {
        asteroid_serial_write("ASTEROID OS: RING3_MAP_FAILED\r\n"); halt_forever();
    }
    for (size_t i=0;i<sizeof(user_program);i++) ((volatile uint8_t *)user_code_page)[i]=user_program[i];
    uintptr_t old_stack=asteroid_tss_get_kernel_stack();
    uintptr_t ring3_stack_top=((uintptr_t)&ring3_kernel_stack[sizeof(ring3_kernel_stack)])&~(uintptr_t)0xFULL;
    asteroid_tss_set_kernel_stack(ring3_stack_top);
    asteroid_syscall_user_test_reset();
    asteroid_serial_write("ASTEROID OS: RING3_ENTERING_CPL3\r\n");
    uintptr_t *user_return_rsp_slot = asteroid_process_user_return_rsp_slot();
    if (user_return_rsp_slot == NULL) {
        asteroid_serial_write("ASTEROID OS: RING3_RETURN_CONTEXT_MISSING\r\n");
        halt_forever();
    }
    asteroid_enter_user_mode((uintptr_t)user_code_va,
                             (uintptr_t)(user_stack_va+ASTEROID_VMM_PAGE_SIZE),
                             user_return_rsp_slot);
    asteroid_tss_set_kernel_stack(old_stack);
    if (!asteroid_syscall_user_test_passed() || asteroid_syscall_user_test_exit_code()!=0) {
        asteroid_serial_write("ASTEROID OS: RING3_ROUNDTRIP_FAILED\r\n"); halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: RING3_ENTERED_CPL3_OK\r\n");
    asteroid_serial_write("ASTEROID OS: RING3_SYSCALL_EXIT_RETURN_OK\r\n");

    /* Re-enter and leave Ring 3 to verify the saved context is reusable. */
    asteroid_syscall_user_test_reset();
    asteroid_enter_user_mode((uintptr_t)user_code_va,
                             (uintptr_t)(user_stack_va+ASTEROID_VMM_PAGE_SIZE),
                             user_return_rsp_slot);
    if (!asteroid_syscall_user_test_passed() ||
        asteroid_syscall_user_test_exit_code() != 0) {
        asteroid_serial_write("ASTEROID OS: RING3_REPEATED_ROUNDTRIP_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: RING3_REPEATED_ROUNDTRIP_OK\r\n");
    (void)asteroid_vmm_unmap_page(user_code_va); (void)asteroid_vmm_unmap_page(user_stack_va);
    (void)asteroid_pmm_free_page(user_code_page); (void)asteroid_pmm_free_page(user_stack_page);


    if (asteroid_scheduler_create(scheduler_test_task_a, NULL) < 0 ||
        asteroid_scheduler_create(scheduler_test_task_b, NULL) < 0 ||
        asteroid_scheduler_task_count() != 5U) {
        asteroid_serial_write("ASTEROID OS: SCHEDULER_CREATE_FAILED\r\n");
        halt_forever();
    }
    __asm__ volatile ("sti" : : : "memory");
    while (scheduler_task_a_runs != 3U || scheduler_task_b_runs != 3U) {
        __asm__ volatile ("hlt" : : : "memory");
    }
    __asm__ volatile ("cli" : : : "memory");
    asteroid_serial_write("ASTEROID OS: PREEMPTIVE_CONTEXT_SWITCH_RETURNED\r\n");
    if (scheduler_task_a_runs != 3U || scheduler_task_b_runs != 3U ||
        asteroid_scheduler_terminated_count() != 2U) {
        asteroid_serial_write("ASTEROID OS: SCHEDULER_ROUND_ROBIN_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PREEMPTIVE_SCHEDULER_ROUND_ROBIN_OK\r\n");

    asteroid_pid_t process_a = asteroid_process_create(
        "process-test-a", process_test_task_a, NULL);
    asteroid_pid_t process_b = asteroid_process_create(
        "process-test-b", process_test_task_b, NULL);
    if (process_a < 2U || process_b <= process_a ||
        asteroid_process_count() != 3U) {
        asteroid_serial_write("ASTEROID OS: PROCESS_CREATE_FAILED\r\n");
        halt_forever();
    }
    uintptr_t process_stack_a = asteroid_process_kernel_stack_top(process_a);
    uintptr_t process_stack_b = asteroid_process_kernel_stack_top(process_b);
    uint64_t process_root_a = asteroid_process_address_space_root(process_a);
    uint64_t process_root_b = asteroid_process_address_space_root(process_b);
    if (process_root_a == 0 || process_root_b == 0 ||
        process_root_a == process_root_b ||
        asteroid_scheduler_current_address_space_root() == process_root_a ||
        asteroid_scheduler_current_address_space_root() == process_root_b) {
        asteroid_serial_write("ASTEROID OS: PROCESS_ADDRESS_SPACE_CREATE_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PROCESS_ADDRESS_SPACES_UNIQUE_OK\r\n");
    if (process_stack_a == 0 || process_stack_b == 0 ||
        process_stack_a == process_stack_b ||
        (process_stack_a & 0xFULL) != 0 || (process_stack_b & 0xFULL) != 0) {
        asteroid_serial_write("ASTEROID OS: PROCESS_KERNEL_STACK_CREATE_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PROCESS_KERNEL_STACKS_UNIQUE_OK\r\n");
    asteroid_serial_write("ASTEROID OS: PROCESS_CREATE_OK\r\n");

    __asm__ volatile ("sti" : : : "memory");
    while (process_task_a_runs != 2U || process_task_b_runs != 2U) {
        __asm__ volatile ("hlt" : : : "memory");
    }
    __asm__ volatile ("cli" : : : "memory");

    asteroid_process_info_t process_info_a;
    asteroid_process_info_t process_info_b;
    if (!asteroid_process_get_info(process_a, &process_info_a) ||
        !asteroid_process_get_info(process_b, &process_info_b) ||
        process_info_a.state != ASTEROID_PROCESS_EXITED ||
        process_info_b.state != ASTEROID_PROCESS_EXITED ||
        process_info_a.parent_pid != 1U || process_info_b.parent_pid != 1U ||
        process_info_a.exit_code != 0 || process_info_b.exit_code != 0 ||
        asteroid_process_current_pid() != 1U ||
        asteroid_process_get_info(999999U, &process_info_a)) {
        asteroid_serial_write("ASTEROID OS: PROCESS_LIFECYCLE_FAILED\r\n");
        halt_forever();
    }
    if (process_kernel_stack_errors != 0 ||
        asteroid_tss_get_kernel_stack() != asteroid_scheduler_current_kernel_stack_top()) {
        asteroid_serial_write("ASTEROID OS: PROCESS_KERNEL_STACK_SWITCH_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PROCESS_KERNEL_STACK_SWITCH_OK\r\n");
    if (process_address_space_errors != 0 ||
        asteroid_scheduler_hardware_address_space_root() !=
            asteroid_scheduler_current_address_space_root()) {
        asteroid_serial_write("ASTEROID OS: PROCESS_ADDRESS_SPACE_SWITCH_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PROCESS_ADDRESS_SPACE_SWITCH_OK\r\n");
    asteroid_serial_write("ASTEROID OS: PROCESS_LIFECYCLE_OK\r\n");

    if (!asteroid_process_reap(process_a) || !asteroid_process_reap(process_b) ||
        asteroid_process_count() != 1U ||
        asteroid_process_get_info(process_a, &process_info_a) ||
        asteroid_process_get_info(process_b, &process_info_b)) {
        asteroid_serial_write("ASTEROID OS: PROCESS_REAP_KERNEL_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PROCESS_REAP_KERNEL_OK\r\n");

    /* Two independent processes execute identical code at identical user VAs. */
    static const uint8_t process_user_program[] = {
        0xB8,4,0,0,0,                /* SYS_WRITE */
        0x31,0xFF,                   /* RDI = invalid/unused buffer (denied before copy) */
        0xBE,1,0,0,0,                /* RSI = 1 byte */
        0xCD,0x80,                   /* int 0x80 */
        0x48,0x83,0xF8,0xF3,         /* expect -EACCES (-13) */
        0x75,0x10,                   /* jne failure */
        0xB8,0,0,0,0,0xCD,0x80,      /* getpid */
        0xB8,2,0,0,0,0x31,0xFF,0xCD,0x80, /* exit(0) */
        0x0F,0x0B                    /* ud2 if exit unexpectedly returns */
    };
    uint64_t pages_before_user_create = asteroid_pmm_free_pages();
    asteroid_pid_t user_process_a = asteroid_process_create_user(
        "ring3-user-a", process_user_program, sizeof(process_user_program));
    asteroid_pid_t user_process_b = asteroid_process_create_user(
        "ring3-user-b", process_user_program, sizeof(process_user_program));
    if (user_process_a < 2U || user_process_b <= user_process_a ||
        asteroid_process_address_space_root(user_process_a) ==
            asteroid_process_address_space_root(user_process_b)) {
        asteroid_serial_write("ASTEROID OS: RING3_PROCESS_CREATE_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: RING3_PROCESS_SPACES_READY_OK\r\n");
    if (asteroid_process_has_capability(user_process_a, ASTEROID_CAP_CONSOLE_WRITE) ||
        asteroid_process_has_capability(user_process_a, ASTEROID_CAP_FILESYSTEM_READ) ||
        !asteroid_process_grant_capabilities(user_process_a,
            ASTEROID_CAP_FILESYSTEM_READ) ||
        asteroid_process_has_capability(user_process_a, ASTEROID_CAP_CONSOLE_WRITE) ||
        !asteroid_process_has_capability(user_process_a, ASTEROID_CAP_FILESYSTEM_READ) ||
        asteroid_process_has_capability(user_process_a, ASTEROID_CAP_FILESYSTEM_DELETE) ||
        asteroid_process_grant_capabilities(user_process_b, (asteroid_capability_mask_t)0x80000000U)) {
        asteroid_serial_write("ASTEROID OS: PROCESS_CAPABILITY_POLICY_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PROCESS_CAPABILITY_DEFAULT_DENY_OK\r\n");


    asteroid_process_info_t user_info_a, user_info_b;
    uint64_t user_process_deadline = asteroid_timer_ticks() + 200U;
    __asm__ volatile ("sti" : : : "memory");
    for (;;) {
        bool have_a = asteroid_process_get_info(user_process_a, &user_info_a);
        bool have_b = asteroid_process_get_info(user_process_b, &user_info_b);
        if (!have_a || !have_b) break;
        if (user_info_a.state == ASTEROID_PROCESS_EXITED &&
            user_info_b.state == ASTEROID_PROCESS_EXITED) break;
        if (asteroid_timer_ticks() >= user_process_deadline) break;
        __asm__ volatile ("hlt" : : : "memory");
    }
    __asm__ volatile ("cli" : : : "memory");
    if (!asteroid_process_get_info(user_process_a, &user_info_a) ||
        !asteroid_process_get_info(user_process_b, &user_info_b) ||
        user_info_a.state != ASTEROID_PROCESS_EXITED ||
        user_info_b.state != ASTEROID_PROCESS_EXITED ||
        user_info_a.exit_code != 0 || user_info_b.exit_code != 0 ||
        asteroid_process_current_pid() != 1U) {
        asteroid_serial_write("ASTEROID OS: RING3_PROCESS_EXECUTION_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: RING3_PROCESS_EXECUTION_OK\r\n");
    /* EXITED processes cannot exercise capabilities. The Ring 3 program
       above verified SYS_WRITE denial while each process was live. Once
       exited, neither process may retain an effective capability. */
    if (asteroid_process_has_capability(user_process_a, ASTEROID_CAP_CONSOLE_WRITE) ||
        asteroid_process_has_capability(user_process_a, ASTEROID_CAP_FILESYSTEM_READ) ||
        asteroid_process_has_capability(user_process_a, ASTEROID_CAP_FILESYSTEM_DELETE) ||
        asteroid_process_has_capability(user_process_b, ASTEROID_CAP_CONSOLE_WRITE) ||
        asteroid_process_has_capability(user_process_b, ASTEROID_CAP_FILESYSTEM_READ)) {
        asteroid_serial_write("ASTEROID OS: SYSCALL_CAPABILITY_ENFORCEMENT_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: SYSCALL_CAPABILITY_ENFORCEMENT_OK\r\n");

    /* Reap only after the scheduler has marked both tasks TERMINATED. */
    if (!asteroid_process_reap(user_process_a) ||
        !asteroid_process_reap(user_process_b) ||
        asteroid_process_count() != 1U ||
        asteroid_process_get_info(user_process_a, &user_info_a) ||
        asteroid_process_get_info(user_process_b, &user_info_b) ||
        asteroid_pmm_free_pages() != pages_before_user_create) {
        asteroid_serial_write("ASTEROID OS: RING3_PROCESS_REAP_FAILED\r\n");
        halt_forever();
    }
    if (asteroid_process_has_capability(user_process_a, ASTEROID_CAP_FILESYSTEM_READ) ||
        asteroid_process_has_capability(user_process_b, ASTEROID_CAP_FILESYSTEM_READ)) {
        asteroid_serial_write("ASTEROID OS: PROCESS_CAPABILITY_REAP_CLEAR_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PROCESS_CAPABILITY_REAP_CLEAR_OK\r\n");
    asteroid_serial_write("ASTEROID OS: RING3_PROCESS_REAP_OK\r\n");

    /* Network syscalls must remain denied until each process receives the
       matching capability. The program checks UDP and TCP socket operations. */
    static const uint8_t network_syscall_denial_program[] = {
        0xB8,10,0,0,0, 0xBF,0x28,0x23,0,0, 0xCD,0x80,
        0x48,0x83,0xF8,0xF3, 0x0F,0x85,0x02,0x01,0,0,
        0xB8,13,0,0,0, 0xBF,0x28,0x23,0,0, 0xCD,0x80,
        0x48,0x83,0xF8,0xF3, 0x0F,0x85,0xEC,0,0,0,
        0xB8,11,0,0,0, 0xBF,0x02,0x02,0,0x0A,
        0xBE,0x40,0x9C,0,0, 0xBA,0x35,0,0,0,
        0x45,0x31,0xD2, 0x45,0x31,0xC0, 0xCD,0x80,
        0x48,0x83,0xF8,0xF3, 0x0F,0x85,0xC6,0,0,0,
        0xB8,12,0,0,0, 0x31,0xFF, 0xCD,0x80,
        0x48,0x83,0xF8,0xF3, 0x0F,0x85,0xB3,0,0,0,
        0xB8,14,0,0,0, 0xBF,0x90,0x1F,0,0, 0xCD,0x80,
        0x48,0x83,0xF8,0xF3, 0x0F,0x85,0x9D,0,0,0,
        0xB8,15,0,0,0, 0xBF,0x90,0x1F,0,0, 0xCD,0x80,
        0x48,0x83,0xF8,0xF3, 0x0F,0x85,0x87,0,0,0,
        0xB8,16,0,0,0, 0xBF,0x90,0x1F,0,0, 0xCD,0x80,
        0x48,0x83,0xF8,0xF3, 0x0F,0x85,0x71,0,0,0,
        0xB8,17,0,0,0, 0x31,0xFF, 0x31,0xF6, 0x31,0xD2,
        0xCD,0x80, 0x48,0x83,0xF8,0xF3, 0x0F,0x85,0x5A,0,0,0,
        0xB8,18,0,0,0, 0x31,0xFF, 0x31,0xF6, 0x31,0xD2,
        0xCD,0x80, 0x48,0x83,0xF8,0xF3, 0x0F,0x85,0x43,0,0,0,
        0xB8,19,0,0,0, 0x31,0xFF, 0xCD,0x80,
        0x48,0x83,0xF8,0xF3, 0x0F,0x85,0x30,0,0,0,
        0xB8,20,0,0,0, 0xBF,0x50,0xC3,0,0,
        0xBE,0x02,0x02,0,0x0A, 0xBA,0x50,0,0,0, 0xCD,0x80,
        0x48,0x83,0xF8,0xF3, 0x0F,0x85,0x10,0,0,0,
        0xB8,0,0,0,0, 0xCD,0x80,
        0xB8,2,0,0,0, 0x31,0xFF, 0xCD,0x80,
        0x0F,0x0B
    };
    asteroid_pid_t network_denial_pid = asteroid_process_create_user(
        "network-deny-test", network_syscall_denial_program,
        sizeof(network_syscall_denial_program));
    if (network_denial_pid < 2U) {
        asteroid_serial_write("ASTEROID OS: NETWORK_SYSCALL_DENIAL_CREATE_FAILED\r\n");
        halt_forever();
    }
    static asteroid_process_info_t network_denial_info;
    uint64_t network_denial_deadline = asteroid_timer_ticks() + 200U;
    __asm__ volatile("sti" : : : "memory");
    while (asteroid_process_get_info(network_denial_pid, &network_denial_info) &&
           network_denial_info.state != ASTEROID_PROCESS_EXITED &&
           asteroid_timer_ticks() < network_denial_deadline)
        __asm__ volatile("hlt" : : : "memory");
    __asm__ volatile("cli" : : : "memory");
    if (!asteroid_process_get_info(network_denial_pid, &network_denial_info) ||
        network_denial_info.state != ASTEROID_PROCESS_EXITED ||
        network_denial_info.exit_code != 0 ||
        !asteroid_process_reap(network_denial_pid)) {
        asteroid_serial_write("ASTEROID OS: NETWORK_SYSCALL_DENIAL_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: NETWORK_SYSCALL_CAPABILITY_DEFAULT_DENY_OK\r\n");

    /* Repeated create/execute/exit/reap cycles exercise process-record and
       scheduler-slot reuse while checking physical-page reclamation. */
    for (uint32_t cycle = 0; cycle < 12U; cycle++) {
        uint64_t pages_before_cycle = asteroid_pmm_free_pages();
        asteroid_pid_t pid = asteroid_process_create_user(
            "ring3-reuse", process_user_program, sizeof(process_user_program));
        if (pid < 2U) {
            asteroid_serial_write("ASTEROID OS: PROCESS_REUSE_CREATE_FAILED\r\n");
            halt_forever();
        }
        /* Keep the metadata buffer at a stable kernel address while the
           boot thread is preempted by the user process under test. */
        static asteroid_process_info_t reuse_info;
        uint64_t deadline = asteroid_timer_ticks() + 200U;
        __asm__ volatile ("sti" : : : "memory");
        while (asteroid_process_get_info(pid, &reuse_info) &&
               reuse_info.state != ASTEROID_PROCESS_EXITED &&
               asteroid_timer_ticks() < deadline)
            __asm__ volatile ("hlt" : : : "memory");
        __asm__ volatile ("cli" : : : "memory");
        if (!asteroid_process_get_info(pid, &reuse_info)) {
            asteroid_serial_write("ASTEROID OS: PROCESS_REUSE_INFO_MISSING pid=");
            serial_write_u32(pid);
            asteroid_serial_write(" count=");
            serial_write_u32(asteroid_process_count());
            asteroid_serial_write(" current=");
            serial_write_u32(asteroid_process_current_pid());
            asteroid_serial_write(" task=");
            serial_write_u32(asteroid_scheduler_current_task_id());
            asteroid_serial_write("\r\n");
            halt_forever();
        }
        if (reuse_info.state != ASTEROID_PROCESS_EXITED || reuse_info.exit_code != 0) {
            asteroid_serial_write("ASTEROID OS: PROCESS_REUSE_EXIT_STATE_FAILED\r\n");
            halt_forever();
        }
        if (!asteroid_process_reap(pid)) {
            asteroid_serial_write("ASTEROID OS: PROCESS_REUSE_REAP_FAILED\r\n");
            halt_forever();
        }
        if (asteroid_process_get_info(pid, &reuse_info)) {
            asteroid_serial_write("ASTEROID OS: PROCESS_REUSE_STALE_INFO_FAILED\r\n");
            halt_forever();
        }
        if (asteroid_process_count() != 1U) {
            asteroid_serial_write("ASTEROID OS: PROCESS_REUSE_COUNT_FAILED\r\n");
            halt_forever();
        }
        if (asteroid_pmm_free_pages() != pages_before_cycle) {
            asteroid_serial_write("ASTEROID OS: PROCESS_REUSE_MEMORY_FAILED\r\n");
            halt_forever();
        }
    }
    asteroid_serial_write("ASTEROID OS: PROCESS_REUSE_STRESS_OK\r\n");

    /* A user-mode invalid-opcode fault must retire only that process. */
    static const uint8_t faulting_user_program[] = { 0x0F, 0x0B }; /* ud2 */
    asteroid_pid_t fault_pid = asteroid_process_create_user(
        "ring3-fault-test", faulting_user_program, sizeof(faulting_user_program));
    if (fault_pid < 2U) {
        asteroid_serial_write("ASTEROID OS: RING3_FAULT_CREATE_FAILED\r\n");
        halt_forever();
    }
    asteroid_process_info_t fault_info;
    uint64_t fault_deadline = asteroid_timer_ticks() + 200U;
    __asm__ volatile ("sti" : : : "memory");
    while (asteroid_timer_ticks() < fault_deadline &&
           (!asteroid_process_get_info(fault_pid, &fault_info) ||
            fault_info.state != ASTEROID_PROCESS_EXITED))
        __asm__ volatile ("hlt" : : : "memory");
    __asm__ volatile ("cli" : : : "memory");
    if (!asteroid_process_get_info(fault_pid, &fault_info) ||
        fault_info.state != ASTEROID_PROCESS_EXITED || fault_info.exit_code != -7 ||
        asteroid_process_current_pid() != 1U) {
        asteroid_serial_write("ASTEROID OS: RING3_FAULT_ISOLATION_FAILED\r\n");
        halt_forever();
    }
    /* Allow the faulting task's trampoline to finish and become reapable. */
    uint64_t reap_deadline = asteroid_timer_ticks() + 20U;
    __asm__ volatile ("sti" : : : "memory");
    while (asteroid_timer_ticks() < reap_deadline) __asm__ volatile ("hlt" : : : "memory");
    __asm__ volatile ("cli" : : : "memory");
    if (!asteroid_process_reap(fault_pid) || asteroid_process_count() != 1U) {
        asteroid_serial_write("ASTEROID OS: RING3_FAULT_REAP_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: RING3_FAULT_ISOLATION_OK\r\n");

    /* Invalid user image sizes must be rejected before allocating any resources. */
    uint64_t pages_before_invalid_image = asteroid_pmm_free_pages();
    if (asteroid_process_create_user("oversized-image", process_user_program,
                                     ASTEROID_PAGE_SIZE + 1U) != 0U ||
        asteroid_pmm_free_pages() != pages_before_invalid_image ||
        asteroid_process_count() != 1U) {
        asteroid_serial_write("ASTEROID OS: PROCESS_CREATE_ROLLBACK_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PROCESS_CREATE_ROLLBACK_OK\r\n");

    /* Fill every non-boot scheduler/process slot, then verify clean rejection. */
    uint64_t pages_before_capacity = asteroid_pmm_free_pages();
    asteroid_pid_t capacity_pids[ASTEROID_PROCESS_MAX - 1U];
    asteroid_process_info_t capacity_info;
    for (uint32_t i = 0; i < ASTEROID_PROCESS_MAX - 1U; i++) {
        capacity_pids[i] = asteroid_process_create_user(
            "capacity-test", process_user_program, sizeof(process_user_program));
        if (capacity_pids[i] < 2U) {
            asteroid_serial_write("ASTEROID OS: PROCESS_CAPACITY_CREATE_FAILED\r\n");
            halt_forever();
        }
    }
    if (asteroid_process_create_user("capacity-overflow", process_user_program,
                                     sizeof(process_user_program)) != 0U ||
        asteroid_process_count() != ASTEROID_PROCESS_MAX ||
        asteroid_scheduler_active_count() != ASTEROID_SCHEDULER_MAX_TASKS) {
        asteroid_serial_write("ASTEROID OS: PROCESS_CAPACITY_LIMIT_FAILED\r\n");
        halt_forever();
    }
    uint64_t capacity_deadline = asteroid_timer_ticks() + 400U;
    __asm__ volatile ("sti" : : : "memory");
    bool capacity_done = false;
    while (asteroid_timer_ticks() < capacity_deadline) {
        capacity_done = true;
        for (uint32_t i = 0; i < ASTEROID_PROCESS_MAX - 1U; i++) {
            if (!asteroid_process_get_info(capacity_pids[i], &capacity_info) ||
                capacity_info.state != ASTEROID_PROCESS_EXITED) {
                capacity_done = false;
                break;
            }
        }
        if (capacity_done) break;
        __asm__ volatile ("hlt" : : : "memory");
    }
    __asm__ volatile ("cli" : : : "memory");
    if (!capacity_done) {
        asteroid_serial_write("ASTEROID OS: PROCESS_CAPACITY_TIMEOUT\r\n");
        halt_forever();
    }
    uint64_t capacity_reap_deadline = asteroid_timer_ticks() + 20U;
    __asm__ volatile ("sti" : : : "memory");
    while (asteroid_timer_ticks() < capacity_reap_deadline)
        __asm__ volatile ("hlt" : : : "memory");
    __asm__ volatile ("cli" : : : "memory");
    for (uint32_t i = 0; i < ASTEROID_PROCESS_MAX - 1U; i++) {
        if (!asteroid_process_reap(capacity_pids[i])) {
            asteroid_serial_write("ASTEROID OS: PROCESS_CAPACITY_REAP_FAILED\r\n");
            halt_forever();
        }
    }
    if (asteroid_process_count() != 1U ||
        asteroid_scheduler_active_count() != 1U ||
        asteroid_pmm_free_pages() != pages_before_capacity) {
        asteroid_serial_write("ASTEROID OS: PROCESS_CAPACITY_RECOVERY_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: PROCESS_CAPACITY_STRESS_OK\r\n");

    if (asteroid_scheduler_task_count() < 3U ||
        asteroid_scheduler_active_count() != 1U) {
        asteroid_serial_write("ASTEROID OS: SCHEDULER_ACCOUNTING_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: SCHEDULER_ACCOUNTING_OK\r\n");
    /* Build a minimal in-memory ELF64 executable and launch it as Ring 3. */
    typedef struct {
        uint8_t ident[16]; uint16_t type, machine; uint32_t version;
        uint64_t entry, phoff, shoff; uint32_t flags;
        uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
    } test_elf_header_t;
    typedef struct {
        uint32_t type, flags; uint64_t offset, vaddr, paddr, filesz, memsz, align;
    } test_elf_program_t;
    static const uint8_t elf_user_code[] = {
        0xB8,0,0,0,0,0xCD,0x80, 0xB8,2,0,0,0,0x31,0xFF,0xCD,0x80,0x0F,0x0B
    };
    static uint8_t elf_image[0x1000 + sizeof(elf_user_code)];
    for (uint32_t i = 0; i < sizeof(elf_image); i++) elf_image[i] = 0;
    test_elf_header_t *elf_header = (test_elf_header_t *)elf_image;
    elf_header->ident[0]=0x7f; elf_header->ident[1]='E';
    elf_header->ident[2]='L'; elf_header->ident[3]='F';
    elf_header->ident[4]=2; elf_header->ident[5]=1; elf_header->ident[6]=1;
    elf_header->type=2; elf_header->machine=62; elf_header->version=1;
    elf_header->entry=0x00400000ULL; elf_header->phoff=sizeof(*elf_header);
    elf_header->ehsize=sizeof(*elf_header);
    elf_header->phentsize=sizeof(test_elf_program_t); elf_header->phnum=1;
    test_elf_program_t *elf_program=(test_elf_program_t *)(elf_image+elf_header->phoff);
    elf_program->type=1; elf_program->flags=5; elf_program->offset=0x1000;
    elf_program->vaddr=0x00400000ULL; elf_program->filesz=sizeof(elf_user_code);
    elf_program->memsz=ASTEROID_PAGE_SIZE; elf_program->align=0x1000;
    for(uint32_t i=0;i<sizeof(elf_user_code);i++)elf_image[0x1000+i]=elf_user_code[i];
    uint64_t pages_before_elf=asteroid_pmm_free_pages();
    asteroid_pid_t elf_pid=asteroid_process_create_elf("elf-smoke",elf_image,sizeof(elf_image));
    if(elf_pid<2U){asteroid_serial_write("ASTEROID OS: ELF_LOAD_CREATE_FAILED\r\n");halt_forever();}
    asteroid_process_info_t elf_info;
    uint64_t elf_deadline=asteroid_timer_ticks()+200U;
    __asm__ volatile("sti" : : : "memory");
    while(asteroid_timer_ticks()<elf_deadline &&
          (!asteroid_process_get_info(elf_pid,&elf_info) ||
           elf_info.state!=ASTEROID_PROCESS_EXITED))
        __asm__ volatile("hlt" : : : "memory");
    __asm__ volatile("cli" : : : "memory");
    if(!asteroid_process_get_info(elf_pid,&elf_info) ||
       elf_info.state!=ASTEROID_PROCESS_EXITED || elf_info.exit_code!=0 ||
       !asteroid_process_reap(elf_pid) ||
       asteroid_pmm_free_pages()!=pages_before_elf){
        asteroid_serial_write("ASTEROID OS: ELF_LOAD_EXECUTION_FAILED\r\n");halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: ELF64_LOAD_EXECUTION_OK\r\n");

    const char *vfs_argv[] = {"fs-smoke", NULL};
    const char *vfs_envp[] = {"ASTEROID_FS=mounted", NULL};
    asteroid_pid_t vfs_pid = asteroid_process_create_elf_from_vfs(
        "filesystem-smoke", "/bin/fs-smoke.elf", vfs_argv, vfs_envp);
    if (vfs_pid < 2U) {
        asteroid_serial_write("ASTEROID OS: VFS_ELF_CREATE_FAILED\r\n");
        halt_forever();
    }
    asteroid_process_info_t vfs_info;
    uint64_t vfs_deadline = asteroid_timer_ticks() + 300U;
    __asm__ volatile("sti" : : : "memory");
    while (asteroid_timer_ticks() < vfs_deadline) {
        if (asteroid_process_get_info(vfs_pid, &vfs_info) &&
            vfs_info.state == ASTEROID_PROCESS_EXITED) break;
        __asm__ volatile("hlt" : : : "memory");
    }
    __asm__ volatile("cli" : : : "memory");
    int32_t vfs_exit_status = -999;
    if (!asteroid_process_get_info(vfs_pid, &vfs_info) ||
        vfs_info.state != ASTEROID_PROCESS_EXITED ||
        asteroid_process_wait(vfs_pid, &vfs_exit_status) != 0 ||
        vfs_exit_status != 0) {
        asteroid_serial_write("ASTEROID OS: VFS_ELF_EXECUTION_FAILED\r\n");
        halt_forever();
    }
    if (asteroid_vfs_stat("/etc/../etc/asteroid-release", &release_stat) ||
        asteroid_vfs_stat("/missing-file", &release_stat)) {
        asteroid_serial_write("ASTEROID OS: VFS_PATH_REJECTION_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: VFS_ELF_EXECUTION_OK\r\n");


    /* Two ELF children share virtual layout but receive independent CR3 roots.
       Their entry code validates argc and envp before reporting success. */
    static const uint8_t argv_user_code[] = {
        0x48,0x8B,0x04,0x24,0x48,0x83,0xF8,0x02,0x75,0x27,
        0x48,0x8B,0x7C,0x24,0x20,0x80,0x3F,0x54,0x75,0x1D,
        0xB8,0x03,0x00,0x00,0x00,0xBF,0x01,0x00,0x00,0x00,0xCD,0x80,
        0x48,0x83,0xF8,0xF6,0x75,0x0B,
        0xB8,0x02,0x00,0x00,0x00,0x31,0xFF,0xCD,0x80,0x0F,0x0B,
        0xB8,0x02,0x00,0x00,0x00,0xBF,0x09,0x00,0x00,0x00,0xCD,0x80,0x0F,0x0B
    };
    static uint8_t argv_elf_image[0x1000 + sizeof(argv_user_code)];
    for (uint32_t i = 0; i < sizeof(argv_elf_image); i++) argv_elf_image[i] = 0;
    test_elf_header_t *argv_header = (test_elf_header_t *)argv_elf_image;
    argv_header->ident[0]=0x7f; argv_header->ident[1]='E';
    argv_header->ident[2]='L'; argv_header->ident[3]='F';
    argv_header->ident[4]=2; argv_header->ident[5]=1; argv_header->ident[6]=1;
    argv_header->type=2; argv_header->machine=62; argv_header->version=1;
    argv_header->entry=0x00400000ULL; argv_header->phoff=sizeof(*argv_header);
    argv_header->ehsize=sizeof(*argv_header);
    argv_header->phentsize=sizeof(test_elf_program_t); argv_header->phnum=1;
    test_elf_program_t *argv_program =
        (test_elf_program_t *)(argv_elf_image + argv_header->phoff);
    argv_program->type=1; argv_program->flags=5; argv_program->offset=0x1000;
    argv_program->vaddr=0x00400000ULL; argv_program->filesz=sizeof(argv_user_code);
    argv_program->memsz=ASTEROID_PAGE_SIZE; argv_program->align=0x1000;
    for (uint32_t i=0;i<sizeof(argv_user_code);i++) argv_elf_image[0x1000+i]=argv_user_code[i];

    const char *child_argv[] = {"program", "hello", NULL};
    const char *child_envp[] = {"TEST=enabled", NULL};
    uint64_t pages_before_multi_elf = asteroid_pmm_free_pages();
    asteroid_pid_t child_a = asteroid_process_create_elf_with_args(
        "argv-child-a", argv_elf_image, sizeof(argv_elf_image), child_argv, child_envp);
    asteroid_pid_t child_b = asteroid_process_create_elf_with_args(
        "argv-child-b", argv_elf_image, sizeof(argv_elf_image), child_argv, child_envp);
    if (child_a < 2U || child_b <= child_a ||
        asteroid_process_address_space_root(child_a) == 0 ||
        asteroid_process_address_space_root(child_b) == 0 ||
        asteroid_process_address_space_root(child_a) ==
            asteroid_process_address_space_root(child_b)) {
        asteroid_serial_write("ASTEROID OS: ELF_MULTI_CREATE_FAILED\r\n"); halt_forever();
    }
    /* This ELF explicitly probes WAITPID's invalid-PID error path. Grant only
       PROCESS_WAIT so the syscall reaches the parent/child validation branch. */
    if (!asteroid_process_grant_capabilities(child_a, ASTEROID_CAP_PROCESS_WAIT) ||
        !asteroid_process_grant_capabilities(child_b, ASTEROID_CAP_PROCESS_WAIT)) {
        asteroid_serial_write("ASTEROID OS: ELF_MULTI_WAIT_CAPABILITY_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: ELF_MULTI_WAIT_CAPABILITY_OK\r\n");
    asteroid_process_info_t child_info_a, child_info_b;
    uint64_t multi_deadline = asteroid_timer_ticks() + 300U;
    __asm__ volatile("sti" : : : "memory");
    while (asteroid_timer_ticks() < multi_deadline) {
        bool done_a = asteroid_process_get_info(child_a, &child_info_a) &&
                      child_info_a.state == ASTEROID_PROCESS_EXITED;
        bool done_b = asteroid_process_get_info(child_b, &child_info_b) &&
                      child_info_b.state == ASTEROID_PROCESS_EXITED;
        if (done_a && done_b) break;
        __asm__ volatile("hlt" : : : "memory");
    }
    __asm__ volatile("cli" : : : "memory");
    int32_t child_status_a = -999, child_status_b = -999;
    if (!asteroid_process_get_info(child_a, &child_info_a) ||
        !asteroid_process_get_info(child_b, &child_info_b) ||
        child_info_a.state != ASTEROID_PROCESS_EXITED ||
        child_info_b.state != ASTEROID_PROCESS_EXITED) {
        asteroid_serial_write("ASTEROID OS: ELF_MULTI_EXIT_STATE_FAILED\r\n"); halt_forever();
    }

    /* EXITED is published by SYS_EXIT before the scheduler task returns from
       its trampoline. Retry wait/reap until both scheduler slots terminate. */
    bool child_a_reaped = false, child_b_reaped = false;
    int32_t child_wait_a = -11, child_wait_b = -11;
    uint64_t child_reap_deadline = asteroid_timer_ticks() + 100U;
    __asm__ volatile("sti" : : : "memory");
    while (asteroid_timer_ticks() < child_reap_deadline &&
           (!child_a_reaped || !child_b_reaped)) {
        if (!child_a_reaped) {
            child_wait_a = asteroid_process_wait(child_a, &child_status_a);
            if (child_wait_a == 0) child_a_reaped = true;
            else if (child_wait_a != -11) break;
        }
        if (!child_b_reaped) {
            child_wait_b = asteroid_process_wait(child_b, &child_status_b);
            if (child_wait_b == 0) child_b_reaped = true;
            else if (child_wait_b != -11) break;
        }
        if (!child_a_reaped || !child_b_reaped)
            __asm__ volatile("hlt" : : : "memory");
    }
    __asm__ volatile("cli" : : : "memory");
    if (!child_a_reaped || !child_b_reaped) {
        asteroid_serial_write("ASTEROID OS: ELF_MULTI_REAP_NOT_READY A=");
        serial_write_u32((uint32_t)child_wait_a);
        asteroid_serial_write(" B=");
        serial_write_u32((uint32_t)child_wait_b);
        asteroid_serial_write("\r\n");
        halt_forever();
    }
    if (child_status_a != 0 || child_status_b != 0) {
        asteroid_serial_write("ASTEROID OS: ELF_MULTI_EXIT_CODE_FAILED A=");
        serial_write_u32((uint32_t)child_status_a);
        asteroid_serial_write(" B=");
        serial_write_u32((uint32_t)child_status_b);
        asteroid_serial_write("\r\n");
        halt_forever();
    }
    if (asteroid_process_count() != 1U) {
        asteroid_serial_write("ASTEROID OS: ELF_MULTI_COUNT_FAILED\r\n");
        halt_forever();
    }
    if (asteroid_pmm_free_pages() != pages_before_multi_elf) {
        asteroid_serial_write("ASTEROID OS: ELF_MULTI_MEMORY_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: ELF_ARGV_ENVP_OK\r\n");
    asteroid_serial_write("ASTEROID OS: WAITPID_SYSCALL_ABI_OK\r\n");
    asteroid_serial_write("ASTEROID OS: ELF_MULTI_PROCESS_ISOLATION_OK\r\n");
    asteroid_serial_write("ASTEROID OS: WAITPID_REAP_OK\r\n");

    /* Malformed images must be rejected without leaking pages or process slots. */
    uint64_t pages_before_bad_elf = asteroid_pmm_free_pages();
    uint32_t processes_before_bad_elf = asteroid_process_count();
    elf_image[0] = 0;
    bool bad_magic_rejected = asteroid_process_create_elf(
        "bad-elf", elf_image, sizeof(elf_image)) == 0U;
    elf_image[0] = 0x7f;
    uint16_t saved_phnum = elf_header->phnum;
    uint64_t saved_phoff = elf_header->phoff;
    uint32_t saved_flags = elf_program->flags;
    uint64_t saved_entry = elf_header->entry;
    elf_header->phoff = sizeof(elf_image) - 1U;
    bool bad_table_rejected = asteroid_process_create_elf(
        "bad-phdr", elf_image, sizeof(elf_image)) == 0U;
    elf_header->phoff = saved_phoff;
    elf_program->flags = 7U;
    bool wx_rejected = asteroid_process_create_elf(
        "wx-elf", elf_image, sizeof(elf_image)) == 0U;
    elf_program->flags = saved_flags;
    elf_header->entry = 0x70000000ULL;
    bool bad_entry_rejected = asteroid_process_create_elf(
        "bad-entry", elf_image, sizeof(elf_image)) == 0U;
    elf_header->entry = saved_entry;
    elf_header->phnum = 2U;
    test_elf_program_t *second_program = elf_program + 1;
    *second_program = *elf_program;
    bool overlap_rejected = asteroid_process_create_elf(
        "overlap-elf", elf_image, sizeof(elf_image)) == 0U;
    elf_header->phnum = saved_phnum;
    if (!bad_magic_rejected || !bad_table_rejected || !wx_rejected ||
        !bad_entry_rejected || !overlap_rejected ||
        asteroid_pmm_free_pages() != pages_before_bad_elf ||
        asteroid_process_count() != processes_before_bad_elf) {
        asteroid_serial_write("ASTEROID OS: ELF_REJECTION_ROLLBACK_FAILED\r\n"); halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: ELF_REJECTION_ROLLBACK_OK\r\n");
    asteroid_serial_write("ASTEROID OS: ELF_MALFORMED_MATRIX_OK\r\n");

#if defined(ASTEROID_TEST_DIVIDE)
    asteroid_serial_write("ASTEROID OS: triggering divide-by-zero test.\r\n");
    __asm__ volatile ("xorq %%rcx, %%rcx; movq $1, %%rax; xorq %%rdx, %%rdx; divq %%rcx"
                      : : : "rax", "rdx", "rcx");
#elif defined(ASTEROID_TEST_INVALID_OPCODE)
    asteroid_serial_write("ASTEROID OS: triggering invalid-opcode test.\r\n");
    __asm__ volatile ("ud2");
#endif

    if (!framebuffer_self_test()) {
        asteroid_serial_write("ASTEROID OS: FRAMEBUFFER_SELF_TEST_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: FRAMEBUFFER_SELF_TEST_OK\r\n");

    if (!graphics_math_self_test()) {
        asteroid_serial_write("ASTEROID OS: GRAPHICS_MATH_SELF_TEST_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: GRAPHICS_MATH_SELF_TEST_OK\r\n");

    if (framebuffer_request.response != NULL &&
        framebuffer_request.response->framebuffer_count > 0 &&
        framebuffer_request.response->framebuffers != NULL &&
        framebuffer_request.response->framebuffers[0] != NULL) {
        struct limine_framebuffer *fb =
            framebuffer_request.response->framebuffers[0];

        framebuffer_driver_context.target = &boot_framebuffer;
        framebuffer_driver_context.source = fb;
        asteroid_driver_descriptor_t framebuffer_driver = {
            "limine-framebuffer", ASTEROID_DRIVER_CLASS_DISPLAY,
            NULL, 0U, framebuffer_driver_initialize,
            framebuffer_driver_shutdown, &framebuffer_driver_context
        };
        asteroid_driver_id_t framebuffer_driver_id = ASTEROID_DRIVER_ID_INVALID;
        if (asteroid_driver_register(&framebuffer_driver, &framebuffer_driver_id) &&
            asteroid_driver_start(framebuffer_driver_id)) {
            if (asteroid_gfx_scene_render(&boot_framebuffer)) {
                asteroid_serial_write("ASTEROID OS: FRAMEBUFFER_INIT_OK\r\n");
                asteroid_serial_write("ASTEROID OS: GRAPHICS_3D_SCENE_RENDER_OK\r\n");
            } else {
                asteroid_serial_write("ASTEROID OS: GRAPHICS_3D_SCENE_RENDER_FAILED\r\n");
                halt_forever();
            }
        } else {
            asteroid_serial_write("ASTEROID OS: FRAMEBUFFER_FORMAT_UNSUPPORTED\r\n");
        }
    } else {
        asteroid_serial_write("ASTEROID OS: FRAMEBUFFER_UNAVAILABLE\r\n");
    }

    asteroid_driver_info_t pci_driver_info, timer_driver_info, keyboard_driver_info;
    if (!asteroid_driver_get_info(pci_driver_id, &pci_driver_info) ||
        !asteroid_driver_get_info(timer_driver_id, &timer_driver_info) ||
        !asteroid_driver_get_info(keyboard_driver_id, &keyboard_driver_info) ||
        pci_driver_info.state != ASTEROID_DRIVER_STATE_RUNNING ||
        timer_driver_info.state != ASTEROID_DRIVER_STATE_RUNNING ||
        keyboard_driver_info.state != ASTEROID_DRIVER_STATE_RUNNING ||
        asteroid_pci_device_count() == 0U ||
        !boot_framebuffer.initialized ||
        asteroid_driver_count() < 4U ||
        asteroid_driver_running_count() < 4U) {
        asteroid_serial_write("ASTEROID OS: DRIVER_MANAGER_BUILTINS_FAILED\r\n");
        halt_forever();
    }
    if (e1000_driver_available) {
        asteroid_driver_info_t e1000_driver_info;
        uint8_t mac_check[6];
        if (!asteroid_driver_get_info(e1000_driver_id, &e1000_driver_info) ||
            e1000_driver_info.state != ASTEROID_DRIVER_STATE_RUNNING ||
            !asteroid_e1000_get_mac(mac_check)) {
            asteroid_serial_write("ASTEROID OS: DRIVER_MANAGER_NETWORK_STATE_FAILED\r\n");
            halt_forever();
        }
    }
    if (persistent_storage_available) {
        asteroid_driver_info_t ata_driver_info;
        if (!asteroid_driver_get_info(ata_driver_id, &ata_driver_info) ||
            ata_driver_info.state != ASTEROID_DRIVER_STATE_RUNNING) {
            asteroid_serial_write("ASTEROID OS: DRIVER_MANAGER_BLOCK_STATE_FAILED\r\n");
            halt_forever();
        }
    }
    asteroid_serial_write("ASTEROID OS: DRIVER_MANAGER_BUILTINS_OK\r\n");

    const char *shell_test_argv[] = {"/bin/asteroid-sh", "--self-test", NULL};
    const char *shell_envp[] = {"PATH=/bin", "OS=ASTEROID", NULL};
    asteroid_pid_t shell_test_pid = asteroid_process_create_elf_from_vfs(
        "shell-self-test", "/bin/asteroid-sh.elf", shell_test_argv, shell_envp);
    if (shell_test_pid < 2U) {
        asteroid_serial_write("ASTEROID OS: USER_SHELL_TEST_CREATE_FAILED\r\n");
        halt_forever();
    }
    const asteroid_capability_mask_t shell_test_capabilities =
        ASTEROID_CAP_CONSOLE_WRITE | ASTEROID_CAP_FILESYSTEM_READ |
        ASTEROID_CAP_FILESYSTEM_WRITE | ASTEROID_CAP_FILESYSTEM_DELETE;
    if (!asteroid_process_grant_capabilities(shell_test_pid,
                                              shell_test_capabilities)) {
        asteroid_serial_write("ASTEROID OS: USER_SHELL_TEST_CAPABILITIES_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: USER_SHELL_TEST_CAPABILITIES_OK\r\n");
    asteroid_process_info_t shell_info;
    int32_t shell_test_status = -999;
    int wait_result = -999;
    bool shell_test_reaped = false;
    uint64_t shell_test_deadline = asteroid_timer_ticks() + 300U;
    __asm__ volatile("sti" : : : "memory");
    while (asteroid_timer_ticks() < shell_test_deadline) {
        if (asteroid_process_get_info(shell_test_pid, &shell_info) &&
            shell_info.state == ASTEROID_PROCESS_EXITED) {
            /* EXITED is published before the scheduler task has completed its
               trampoline. Wait/reap only after the scheduler reports it dead. */
            wait_result = asteroid_process_wait(shell_test_pid, &shell_test_status);
            if (wait_result == 0) {
                shell_test_reaped = true;
                break;
            }
        }
        __asm__ volatile("hlt" : : : "memory");
    }
    __asm__ volatile("cli" : : : "memory");
    if (!shell_test_reaped) {
        if (wait_result == -10)
            asteroid_serial_write("ASTEROID OS: USER_SHELL_WAIT_PARENT_FAILED\r\n");
        else if (wait_result == -11)
            asteroid_serial_write("ASTEROID OS: USER_SHELL_WAIT_TASK_NOT_TERMINATED\r\n");
        else
            asteroid_serial_write("ASTEROID OS: USER_SHELL_WAIT_TIMEOUT\r\n");
        halt_forever();
    }
    if (shell_test_status != 0) {
        asteroid_serial_write("ASTEROID OS: USER_SHELL_EXIT_CODE_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: USER_SHELL_SELF_TEST_OK\r\n");

    const char *shell_argv[] = {"/bin/asteroid-sh", NULL};
    asteroid_pid_t shell_pid = asteroid_process_create_elf_from_vfs(
        "asteroid-shell", "/bin/asteroid-sh.elf", shell_argv, shell_envp);
    if (shell_pid < 2U) {
        asteroid_serial_write("ASTEROID OS: USER_SHELL_CREATE_FAILED\r\n");
        halt_forever();
    }
    const asteroid_capability_mask_t shell_capabilities =
        ASTEROID_CAP_CONSOLE_READ | ASTEROID_CAP_CONSOLE_WRITE |
        ASTEROID_CAP_FILESYSTEM_READ | ASTEROID_CAP_FILESYSTEM_WRITE |
        ASTEROID_CAP_FILESYSTEM_DELETE;
    if (!asteroid_process_grant_capabilities(shell_pid, shell_capabilities)) {
        asteroid_serial_write("ASTEROID OS: USER_SHELL_CAPABILITIES_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: USER_SHELL_CAPABILITIES_OK\r\n");
    asteroid_serial_write("ASTEROID OS: USER_SHELL_READY_OK\r\n");

    asteroid_netbuf_init();
    asteroid_firewall_reset();
    asteroid_tcp_stack_init();
    if (e1000_driver_available) {
        static const uint8_t asteroid_qemu_ipv4[4] = {10U,0U,2U,15U};
        static const uint8_t asteroid_qemu_netmask[4] = {255U,255U,255U,0U};
        uint8_t network_mac[6];
        if (!asteroid_e1000_get_mac(network_mac) ||
            !asteroid_net_init(network_mac, asteroid_qemu_ipv4,
                               asteroid_qemu_netmask)) {
            asteroid_serial_write("ASTEROID OS: NETWORK_CONFIG_INIT_FAILED\r\n");
            halt_forever();
        }
        asteroid_serial_write("ASTEROID OS: NETWORK_INTERFACE_CONFIGURED_OK\r\n");
    } else {
        asteroid_serial_write("ASTEROID OS: NETWORK_INTERFACE_UNAVAILABLE_OK\r\n");
    }
    asteroid_serial_write("ASTEROID OS: NETBUF_POOL_INIT_OK\r\n");
    asteroid_serial_write("ASTEROID OS: NETWORK_FIREWALL_DEFAULT_DENY_OK\r\n");

    {
        const char *stream_argv[] = {"stream-smoke", NULL};
        const char *stream_envp[] = {"ASTEROID_STREAM_ABI=1", NULL};
        bool stream_tcp_peer_ready = false;
        if (e1000_driver_available && asteroid_random_is_ready()) {
            if (!asteroid_firewall_add_rule(ASTEROID_FIREWALL_EGRESS,
                    ASTEROID_NET_ETHERTYPE_ARP, ASTEROID_FIREWALL_ALLOW) ||
                !asteroid_firewall_add_rule(ASTEROID_FIREWALL_INGRESS,
                    ASTEROID_NET_ETHERTYPE_ARP, ASTEROID_FIREWALL_ALLOW) ||
                asteroid_net_arp_request(0x0A000202U) != 0) {
                asteroid_serial_write("ASTEROID OS: STREAM_TCP_PEER_ARP_SETUP_FAILED\r\n");
                halt_forever();
            }
            uint64_t arp_deadline = asteroid_timer_ticks() + 300U;
            __asm__ volatile("sti" : : : "memory");
            uint8_t peer_mac[6];
            const uint8_t peer_ip[4] = {10U, 0U, 2U, 2U};
            while (asteroid_timer_ticks() < arp_deadline &&
                   !asteroid_net_arp_lookup(peer_ip, peer_mac)) {
                (void)asteroid_net_poll();
                asteroid_tcp_stack_tick();
                __asm__ volatile("hlt" : : : "memory");
            }
            __asm__ volatile("cli" : : : "memory");
            if (!asteroid_net_arp_lookup(peer_ip, peer_mac) ||
                !asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_EGRESS,
                    0x0A00020FU, 0xFFFFFFFFU, 0x0A000202U, 0xFFFFFFFFU,
                    6U, 40000U, 18089U, ASTEROID_FIREWALL_ALLOW) ||
                !asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_INGRESS,
                    0x0A000202U, 0xFFFFFFFFU, 0x0A00020FU, 0xFFFFFFFFU,
                    6U, 18089U, 40000U, ASTEROID_FIREWALL_ALLOW)) {
                asteroid_serial_write("ASTEROID OS: STREAM_TCP_PEER_FIREWALL_SETUP_FAILED\r\n");
                halt_forever();
            }
            stream_tcp_peer_ready = true;
        }
        /* Resolve the peer before publishing the user task as READY. */
        __asm__ volatile("cli" : : : "memory");
        asteroid_pid_t stream_pid = asteroid_process_create_elf_from_vfs(
            "stream-abi-smoke", "/bin/stream-smoke.elf",
            stream_argv, stream_envp);
        if (stream_pid < 2U) {
            asteroid_serial_write("ASTEROID OS: STREAM_ABI_TEST_PROCESS_CREATE_FAILED PID=");
            serial_write_u32(stream_pid);
            asteroid_serial_write("\r\n");
            halt_forever();
        }
        if (!asteroid_process_grant_capabilities(stream_pid,
                ASTEROID_CAP_NETWORK_BIND | ASTEROID_CAP_NETWORK_SEND |
                ASTEROID_CAP_NETWORK_RECEIVE)) {
            asteroid_serial_write("ASTEROID OS: STREAM_ABI_TEST_CAPABILITY_GRANT_FAILED CURRENT_PID=");
            serial_write_u32(asteroid_process_current_pid());
            asteroid_serial_write(" TARGET_PID=");
            serial_write_u32(stream_pid);
            asteroid_serial_write("\r\n");
            halt_forever();
        }
        asteroid_process_info_t stream_info;
        uint64_t stream_deadline = asteroid_timer_ticks() + 1500U;
        __asm__ volatile("sti" : : : "memory");
        while (asteroid_timer_ticks() < stream_deadline) {
            if (asteroid_process_get_info(stream_pid, &stream_info) &&
                stream_info.state == ASTEROID_PROCESS_EXITED) break;
            /* Service NIC RX while the Ring 3 task sleeps in TCP_WAIT. */
            if (e1000_driver_available) (void)asteroid_net_poll();
            asteroid_tcp_stack_tick();
            __asm__ volatile("hlt" : : : "memory");
        }
        __asm__ volatile("cli" : : : "memory");
        int32_t stream_status = -999;
        int32_t stream_wait_result = asteroid_process_wait(stream_pid, &stream_status);
        if (stream_wait_result != 0 || stream_status != 0) {
            asteroid_serial_write("ASTEROID OS: STREAM_ABI_RING3_EXECUTION_FAILED WAIT=");
            serial_write_u32((uint32_t)stream_wait_result);
            asteroid_serial_write(" EXIT=");
            serial_write_u32((uint32_t)stream_status);
            asteroid_serial_write("\r\n");
            halt_forever();
        }
        if (stream_tcp_peer_ready) {
            asteroid_firewall_reset();
            if (asteroid_firewall_rule_count() != 0U) {
                asteroid_serial_write("ASTEROID OS: STREAM_TCP_FIREWALL_CLEANUP_FAILED\r\n");
                halt_forever();
            }
            asteroid_serial_write("ASTEROID OS: STREAM_TCP_RING3_E2E_AND_WAIT_OK\r\n");
            /* Keep this test's gateway neighbour from changing the later
               capability-deny test's expected ARP-miss path. */
            asteroid_net_arp_cache_flush();
        }
        asteroid_serial_write("ASTEROID OS: STREAM_ABI_RING3_EXECUTION_OK\r\n");
    }

    if (!run_ring3_user_smoke("elf-data-smoke", "/bin/elf-data-smoke.elf", 0U)) {
        asteroid_serial_write("ASTEROID OS: RING3_ELF_DATA_BSS_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: RING3_ELF_DATA_BSS_OK\r\n");

    if (asteroid_random_is_ready()) {
        if (!run_ring3_user_smoke("random-smoke", "/bin/random-smoke.elf",
                                    ASTEROID_CAP_RANDOM)) {
            asteroid_serial_write("ASTEROID OS: RING3_RANDOM_READY_FAILED\r\n");
            halt_forever();
        }
        asteroid_serial_write("ASTEROID OS: RING3_RANDOM_READY_OK\r\n");

#if !defined(ASTEROID_TEST_DIVIDE) && !defined(ASTEROID_TEST_INVALID_OPCODE)
        if (e1000_driver_available) {
            static const uint16_t roughtime_ports[3] = {18101U,18102U,18103U};
            static const uint8_t peer_ip[4] = {10U,0U,2U,2U};
            uint8_t peer_mac[6];
            if (!asteroid_firewall_add_rule(ASTEROID_FIREWALL_EGRESS,
                    ASTEROID_NET_ETHERTYPE_ARP, ASTEROID_FIREWALL_ALLOW) ||
                !asteroid_firewall_add_rule(ASTEROID_FIREWALL_INGRESS,
                    ASTEROID_NET_ETHERTYPE_ARP, ASTEROID_FIREWALL_ALLOW) ||
                asteroid_net_arp_request(0x0A000202U) != 0) {
                asteroid_serial_write("ASTEROID OS: ROUGHTIME_PEER_ARP_SETUP_FAILED\\r\\n");
                halt_forever();
            }
            uint64_t arp_deadline = asteroid_timer_ticks() + 300U;
            __asm__ volatile("sti" : : : "memory");
            while (asteroid_timer_ticks() < arp_deadline &&
                   !asteroid_net_arp_lookup(peer_ip, peer_mac)) {
                (void)asteroid_net_poll();
                asteroid_tcp_stack_tick();
                __asm__ volatile("hlt" : : : "memory");
            }
            __asm__ volatile("cli" : : : "memory");
            if (!asteroid_net_arp_lookup(peer_ip, peer_mac)) {
                asteroid_serial_write("ASTEROID OS: ROUGHTIME_PEER_ARP_RESOLUTION_FAILED\\r\\n");
                halt_forever();
            }
            for (uint32_t i = 0U; i < 3U; ++i) {
                if (!asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_EGRESS,
                        0x0A00020FU, 0xFFFFFFFFU, 0x0A000202U, 0xFFFFFFFFU,
                        6U, 0U, roughtime_ports[i], ASTEROID_FIREWALL_ALLOW) ||
                    !asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_INGRESS,
                        0x0A000202U, 0xFFFFFFFFU, 0x0A00020FU, 0xFFFFFFFFU,
                        6U, roughtime_ports[i], 0U, ASTEROID_FIREWALL_ALLOW)) {
                    asteroid_serial_write("ASTEROID OS: ROUGHTIME_PEER_FIREWALL_SETUP_FAILED\\r\\n");
                    halt_forever();
                }
            }
            if (!asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_EGRESS,
                    0x0A00020FU, 0xFFFFFFFFU, 0x0A000202U, 0xFFFFFFFFU,
                    6U, 43000U, 18443U, ASTEROID_FIREWALL_ALLOW) ||
                !asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_INGRESS,
                    0x0A000202U, 0xFFFFFFFFU, 0x0A00020FU, 0xFFFFFFFFU,
                    6U, 18443U, 43000U, ASTEROID_FIREWALL_ALLOW)) {
                asteroid_serial_write("ASTEROID OS: TLS_PEER_FIREWALL_SETUP_FAILED\\r\\n");
                halt_forever();
            }
            if (!asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_EGRESS,
                    0x0A00020FU, 0xFFFFFFFFU, 0x0A000202U, 0xFFFFFFFFU,
                    6U, 43001U, 18444U, ASTEROID_FIREWALL_ALLOW) ||
                !asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_INGRESS,
                    0x0A000202U, 0xFFFFFFFFU, 0x0A00020FU, 0xFFFFFFFFU,
                    6U, 18444U, 43001U, ASTEROID_FIREWALL_ALLOW)) {
                asteroid_serial_write("ASTEROID OS: TLS_HYBRID_PEER_FIREWALL_SETUP_FAILED\r\n");
                halt_forever();
            }
            if (!asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_EGRESS,
                    0x0A00020FU, 0xFFFFFFFFU, 0x0A000202U, 0xFFFFFFFFU,
                    6U, 43002U, 18445U, ASTEROID_FIREWALL_ALLOW) ||
                !asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_INGRESS,
                    0x0A000202U, 0xFFFFFFFFU, 0x0A00020FU, 0xFFFFFFFFU,
                    6U, 18445U, 43002U, ASTEROID_FIREWALL_ALLOW)) {
                asteroid_serial_write("ASTEROID OS: GNUTLS_PEER_FIREWALL_SETUP_FAILED\r\n");
                halt_forever();
            }
        }
        if (!run_ring3_user_smoke_timeout("openssl-smoke",
                "/bin/openssl-smoke.elf",
                ASTEROID_CAP_RANDOM | ASTEROID_CAP_NETWORK_BIND |
                ASTEROID_CAP_NETWORK_SEND | ASTEROID_CAP_NETWORK_RECEIVE,
                2500U, true)) {
            asteroid_serial_write("ASTEROID OS: OPENSSL_RING3_RUNTIME_FAILED\r\n");
            halt_forever();
        }
        asteroid_serial_write("ASTEROID OS: OPENSSL_RING3_RUNTIME_OK\r\n");
        asteroid_serial_write("ASTEROID OS: OPENSSL_CLEANSE_ZEROING_RING3_OK\r\n");
        asteroid_serial_write("ASTEROID OS: TLS_HANDSHAKE_PERF_BOUNDS_OK\r\n");
        asteroid_serial_write("ASTEROID OS: MLDSA65_CERT_AUTH_RING3_OK\r\n");
        asteroid_serial_write("ASTEROID OS: GNUTLS_TLS13_RING3_INTEROP_OK\r\n");
        asteroid_serial_write("ASTEROID OS: GNUTLS_TLS13_RING3_INTEROP_OK\r\n");
        asteroid_serial_write("ASTEROID OS: TLS13_HYBRID_RING3_E2E_OK\r\n");
        if (e1000_driver_available) {
            asteroid_firewall_reset();
            asteroid_net_arp_cache_flush();
            asteroid_serial_write("ASTEROID OS: ROUGHTIME_TCP_QUORUM_E2E_OK\r\n");
        }
#endif
    } else {
        if (!run_ring3_user_smoke("random-fail-closed",
                                    "/bin/random-fail-closed-smoke.elf",
                                    ASTEROID_CAP_RANDOM)) {
            asteroid_serial_write("ASTEROID OS: RING3_RANDOM_FAIL_CLOSED_FAILED\r\n");
            halt_forever();
        }
        asteroid_serial_write("ASTEROID OS: RING3_RANDOM_FAIL_CLOSED_OK\r\n");
    }
    if (!run_ring3_user_smoke("random-denied",
                                "/bin/random-denied-smoke.elf", 0U)) {
        asteroid_serial_write("ASTEROID OS: RING3_RANDOM_CAPABILITY_DENIED_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: RING3_RANDOM_CAPABILITY_DENIED_OK\r\n");

    if (e1000_driver_available) {
        if (!qemu_network_dns_self_test()) {
            asteroid_serial_write("ASTEROID OS: QEMU_E1000_DNS_FLOW_FAILED\r\n");
            halt_forever();
        }
        asteroid_serial_write("ASTEROID OS: QEMU_E1000_ARP_UDP_DNS_FLOW_OK\r\n");
    }

    if (e1000_driver_available && !asteroid_random_is_ready()) {
        uint32_t unavailable_socket = 0U;
        if (asteroid_tcp_listen_process(2U, 65000U) ||
            asteroid_tcp_connect_process(2U, 65001U, 0x0A000203U, 53U,
                                         &unavailable_socket) != -19) {
            asteroid_serial_write("ASTEROID OS: TCP_RANDOM_FAIL_CLOSED_FAILED\r\n");
            halt_forever();
        }
        asteroid_serial_write("ASTEROID OS: TCP_RANDOM_FAIL_CLOSED_OK\r\n");
    }

    if (e1000_driver_available && asteroid_random_is_ready()) {
    /* Re-establish the ARP-miss precondition after the DNS self-test. */
    asteroid_net_arp_cache_flush();
    /* Exercise the authorized Ring 3 TCP listener and UDP bind/send path with a temporary,
       explicit ARP egress rule. The default-deny policy is restored after. */
    static const uint8_t network_capability_allow_program[] = {
        0xB8,14,0,0,0, 0xBF,0x90,0x1F,0,0, 0xCD,0x80,
        0x48,0x83,0xF8,0x00, 0x0F,0x85,0xAA,0,0,0,
        0xB8,16,0,0,0, 0xBF,0x90,0x1F,0,0, 0xCD,0x80,
        0x48,0x83,0xF8,0xF5, 0x0F,0x85,0x94,0,0,0,
        0xB8,15,0,0,0, 0xBF,0x90,0x1F,0,0, 0xCD,0x80,
        0x48,0x83,0xF8,0x00, 0x0F,0x85,0x7E,0,0,0,
        0xB8,10,0,0,0, 0xBF,0x8C,0x23,0,0, 0xCD,0x80,
        0x48,0x83,0xF8,0x00, 0x0F,0x85,0x68,0,0,0,
        0xB8,11,0,0,0, 0xBF,0x02,0x02,0,0x0A,
        0xBE,0x8C,0x23,0,0, 0xBA,0x35,0,0,0,
        0x45,0x31,0xD2, 0x45,0x31,0xC0, 0xCD,0x80,
        0x48,0x83,0xF8,0xF5, 0x0F,0x85,0x42,0,0,0,
        0xB8,20,0,0,0, 0xBF,0x51,0xC3,0,0,
        0xBE,0x02,0x02,0,0x0A, 0xBA,0x50,0,0,0, 0xCD,0x80,
        0x48,0x83,0xF8,0xF5, 0x0F,0x85,0x22,0,0,0,
        0xB8,12,0,0,0, 0x48,0x8D,0xBC,0x24,0xA8,0xFD,0xFF,0xFF,
        0xCD,0x80, 0x48,0x83,0xF8,0xF5, 0x0F,0x85,0x09,0,0,0,
        0xB8,2,0,0,0, 0x31,0xFF, 0xCD,0x80,
        0x0F,0x0B
    };
    if (asteroid_firewall_rule_count() != 0U ||
        !asteroid_firewall_add_rule(ASTEROID_FIREWALL_EGRESS,
            ASTEROID_NET_ETHERTYPE_ARP, ASTEROID_FIREWALL_ALLOW)) {
        asteroid_serial_write("ASTEROID OS: NETWORK_CAPABILITY_POLICY_SETUP_FAILED\r\n");
        halt_forever();
    }
    asteroid_pid_t network_allow_pid = asteroid_process_create_user(
        "network-allow-test", network_capability_allow_program,
        sizeof(network_capability_allow_program));
    if (network_allow_pid < 2U ||
        !asteroid_process_grant_capabilities(network_allow_pid,
            ASTEROID_CAP_NETWORK_BIND | ASTEROID_CAP_NETWORK_SEND |
            ASTEROID_CAP_NETWORK_RECEIVE)) {
        asteroid_serial_write("ASTEROID OS: NETWORK_CAPABILITY_GRANT_FAILED\r\n");
        halt_forever();
    }
    static asteroid_process_info_t network_allow_info;
    uint64_t network_allow_deadline = asteroid_timer_ticks() + 200U;
    __asm__ volatile("sti" : : : "memory");
    while (asteroid_process_get_info(network_allow_pid, &network_allow_info) &&
           network_allow_info.state != ASTEROID_PROCESS_EXITED &&
           asteroid_timer_ticks() < network_allow_deadline)
        __asm__ volatile("hlt" : : : "memory");
    __asm__ volatile("cli" : : : "memory");
    if (!asteroid_process_get_info(network_allow_pid, &network_allow_info) ||
        network_allow_info.state != ASTEROID_PROCESS_EXITED ||
        network_allow_info.exit_code != 0 ||
        asteroid_udp_process_owns_port(network_allow_pid, 9100U) ||
        !asteroid_process_reap(network_allow_pid)) {
        asteroid_serial_write("ASTEROID OS: NETWORK_CAPABILITY_ALLOW_FAILED\r\n");
        halt_forever();
    }
    asteroid_firewall_reset();
    if (asteroid_firewall_rule_count() != 0U) {
        asteroid_serial_write("ASTEROID OS: NETWORK_DEFAULT_DENY_RESTORE_FAILED\r\n");
        halt_forever();
    }
    asteroid_serial_write("ASTEROID OS: NETWORK_SYSCALL_CAPABILITY_ALLOW_AND_CLEANUP_OK\r\n");
    } else if (!e1000_driver_available) {
        asteroid_serial_write("ASTEROID OS: NETWORK_CAPABILITY_QEMU_TEST_SKIPPED_NO_NIC\r\n");
    } else {
        asteroid_serial_write("ASTEROID OS: NETWORK_CAPABILITY_QEMU_TEST_SKIPPED_NO_RNG\r\n");
    }
    asteroid_serial_write("ASTEROID OS: BOOT_OK\r\n");
    __asm__ volatile("sti" : : : "memory");
    for (;;) {
        if (e1000_driver_available) (void)asteroid_net_poll();
        asteroid_tcp_stack_tick();
        __asm__ volatile("hlt" : : : "memory");
    }
}
