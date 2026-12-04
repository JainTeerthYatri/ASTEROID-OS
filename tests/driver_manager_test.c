#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <asteroid/driver.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "driver manager test failed at line %d: %s\n", \
                __LINE__, #condition); \
        return 1; \
    } \
} while (0)

typedef struct {
    bool initialize_result;
    uint32_t initialize_calls;
    uint32_t shutdown_calls;
    uint32_t shutdown_tag;
} fake_driver_t;

static uint32_t shutdown_order[8];
static uint32_t shutdown_order_count;

static bool fake_initialize(void *context) {
    fake_driver_t *driver = (fake_driver_t *)context;
    if (driver == NULL) return false;
    driver->initialize_calls++;
    return driver->initialize_result;
}

static void fake_shutdown(void *context) {
    fake_driver_t *driver = (fake_driver_t *)context;
    if (driver != NULL) {
        driver->shutdown_calls++;
        if (shutdown_order_count < 8U)
            shutdown_order[shutdown_order_count++] = driver->shutdown_tag;
    }
}

int main(void) {
    CHECK(asteroid_driver_count() == 0U);
    CHECK(asteroid_driver_manager_init());
    CHECK(!asteroid_driver_manager_init());
    CHECK(asteroid_driver_count() == 0U);

    fake_driver_t timer = { true, 0U, 0U, 1U };
    fake_driver_t keyboard = { true, 0U, 0U, 2U };
    fake_driver_t mouse = { true, 0U, 0U, 3U };
    fake_driver_t failed = { false, 0U, 0U, 4U };

    const asteroid_driver_resource_t timer_resources[] = {
        { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x40U, 4U, 0U },
        { ASTEROID_DRIVER_RESOURCE_IRQ, 0U, 1U, 0U }
    };
    const asteroid_driver_resource_t keyboard_resources[] = {
        { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x60U, 1U,
          ASTEROID_DRIVER_RESOURCE_SHARED },
        { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x64U, 1U,
          ASTEROID_DRIVER_RESOURCE_SHARED },
        { ASTEROID_DRIVER_RESOURCE_IRQ, 1U, 1U, 0U }
    };
    const asteroid_driver_resource_t mouse_resources[] = {
        { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x60U, 1U,
          ASTEROID_DRIVER_RESOURCE_SHARED },
        { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x64U, 1U,
          ASTEROID_DRIVER_RESOURCE_SHARED },
        { ASTEROID_DRIVER_RESOURCE_IRQ, 12U, 1U, 0U }
    };

    asteroid_driver_descriptor_t descriptor = {
        "pit-timer", ASTEROID_DRIVER_CLASS_TIMER,
        timer_resources, 2U, fake_initialize, fake_shutdown, &timer
    };
    asteroid_driver_id_t timer_id = ASTEROID_DRIVER_ID_INVALID;
    CHECK(asteroid_driver_register(&descriptor, &timer_id));
    CHECK(timer_id != ASTEROID_DRIVER_ID_INVALID);
    CHECK(asteroid_driver_count() == 1U);

    asteroid_driver_info_t info;
    CHECK(asteroid_driver_get_info(timer_id, &info));
    CHECK(strcmp(info.name, "pit-timer") == 0);
    CHECK(info.driver_class == ASTEROID_DRIVER_CLASS_TIMER);
    CHECK(info.state == ASTEROID_DRIVER_STATE_REGISTERED);
    CHECK(info.resource_count == 2U);

    asteroid_driver_descriptor_t duplicate = descriptor;
    duplicate.context = &keyboard;
    asteroid_driver_id_t unused_id = 0U;
    CHECK(!asteroid_driver_register(&duplicate, &unused_id));

    const asteroid_driver_resource_t irq_conflict[] = {
        { ASTEROID_DRIVER_RESOURCE_IRQ, 0U, 1U, 0U }
    };
    asteroid_driver_descriptor_t conflict = {
        "irq-conflict", ASTEROID_DRIVER_CLASS_OTHER,
        irq_conflict, 1U, fake_initialize, fake_shutdown, &keyboard
    };
    CHECK(!asteroid_driver_register(&conflict, &unused_id));

    const asteroid_driver_resource_t port_conflict[] = {
        { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x42U, 2U, 0U }
    };
    conflict.name = "port-conflict";
    conflict.resources = port_conflict;
    CHECK(!asteroid_driver_register(&conflict, &unused_id));

    asteroid_driver_descriptor_t keyboard_descriptor = {
        "ps2-keyboard", ASTEROID_DRIVER_CLASS_INPUT,
        keyboard_resources, 3U, fake_initialize, fake_shutdown, &keyboard
    };
    asteroid_driver_id_t keyboard_id = 0U;
    CHECK(asteroid_driver_register(&keyboard_descriptor, &keyboard_id));

    asteroid_driver_descriptor_t mouse_descriptor = {
        "ps2-mouse", ASTEROID_DRIVER_CLASS_INPUT,
        mouse_resources, 3U, fake_initialize, fake_shutdown, &mouse
    };
    asteroid_driver_id_t mouse_id = 0U;
    CHECK(asteroid_driver_register(&mouse_descriptor, &mouse_id));

    const asteroid_driver_resource_t invalid_mmio[] = {
        { ASTEROID_DRIVER_RESOURCE_MMIO, UINT64_MAX - 3U, 8U, 0U }
    };
    conflict.name = "invalid-mmio";
    conflict.resources = invalid_mmio;
    CHECK(!asteroid_driver_register(&conflict, &unused_id));

    const asteroid_driver_resource_t invalid_irq[] = {
        { ASTEROID_DRIVER_RESOURCE_IRQ, 256U, 1U, 0U }
    };
    conflict.name = "invalid-irq";
    conflict.resources = invalid_irq;
    CHECK(!asteroid_driver_register(&conflict, &unused_id));

    const asteroid_driver_resource_t invalid_dma[] = {
        { ASTEROID_DRIVER_RESOURCE_DMA, 8U, 1U, 0U }
    };
    conflict.name = "invalid-dma";
    conflict.resources = invalid_dma;
    CHECK(!asteroid_driver_register(&conflict, &unused_id));

    const asteroid_driver_resource_t unshared_ps2[] = {
        { ASTEROID_DRIVER_RESOURCE_IO_PORT, 0x60U, 1U, 0U }
    };
    conflict.name = "unshared-ps2";
    conflict.resources = unshared_ps2;
    CHECK(!asteroid_driver_register(&conflict, &unused_id));

    const asteroid_driver_resource_t mmio_owner_resources[] = {
        { ASTEROID_DRIVER_RESOURCE_MMIO, 0xF0000000ULL, 0x4000U, 0U }
    };
    const asteroid_driver_resource_t mmio_conflict_resources[] = {
        { ASTEROID_DRIVER_RESOURCE_MMIO, 0xF0002000ULL, 0x1000U, 0U }
    };
    asteroid_driver_descriptor_t mmio_owner_descriptor = {
        "mmio-owner", ASTEROID_DRIVER_CLASS_DISPLAY,
        mmio_owner_resources, 1U, fake_initialize, fake_shutdown, &keyboard
    };
    asteroid_driver_id_t mmio_owner_id = 0U;
    CHECK(asteroid_driver_register(&mmio_owner_descriptor, &mmio_owner_id));
    conflict.name = "mmio-overlap";
    conflict.resources = mmio_conflict_resources;
    CHECK(!asteroid_driver_register(&conflict, &unused_id));
    CHECK(asteroid_driver_unregister(mmio_owner_id));

    const asteroid_driver_resource_t dma_owner_resources[] = {
        { ASTEROID_DRIVER_RESOURCE_DMA, 3U, 1U, 0U }
    };
    asteroid_driver_descriptor_t dma_owner_descriptor = {
        "dma-owner", ASTEROID_DRIVER_CLASS_BLOCK,
        dma_owner_resources, 1U, fake_initialize, fake_shutdown, &keyboard
    };
    asteroid_driver_id_t dma_owner_id = 0U;
    CHECK(asteroid_driver_register(&dma_owner_descriptor, &dma_owner_id));
    conflict.name = "dma-overlap";
    conflict.resources = dma_owner_resources;
    CHECK(!asteroid_driver_register(&conflict, &unused_id));
    CHECK(asteroid_driver_unregister(dma_owner_id));

    CHECK(asteroid_driver_start(timer_id));
    CHECK(timer.initialize_calls == 1U);
    CHECK(asteroid_driver_running_count() == 1U);
    CHECK(!asteroid_driver_start(timer_id));
    CHECK(asteroid_driver_stop(timer_id));
    CHECK(timer.shutdown_calls == 1U);
    CHECK(!asteroid_driver_stop(timer_id));

    /* Deliberately start out of registration order. Shutdown must follow
       reverse successful-start order, not reverse slot order. */
    CHECK(asteroid_driver_start(keyboard_id));
    CHECK(asteroid_driver_start(timer_id));
    CHECK(asteroid_driver_start(mouse_id));
    CHECK(asteroid_driver_running_count() == 3U);
    shutdown_order_count = 0U;
    asteroid_driver_shutdown_all();
    CHECK(shutdown_order_count == 3U);
    CHECK(shutdown_order[0] == 3U);
    CHECK(shutdown_order[1] == 1U);
    CHECK(shutdown_order[2] == 2U);
    CHECK(asteroid_driver_running_count() == 0U);
    CHECK(timer.shutdown_calls == 2U);
    CHECK(keyboard.shutdown_calls == 1U);
    CHECK(mouse.shutdown_calls == 1U);

    asteroid_driver_descriptor_t failed_descriptor = {
        "failed-driver", ASTEROID_DRIVER_CLASS_OTHER,
        NULL, 0U, fake_initialize, fake_shutdown, &failed
    };
    asteroid_driver_id_t failed_id = 0U;
    CHECK(asteroid_driver_register(&failed_descriptor, &failed_id));
    CHECK(!asteroid_driver_start(failed_id));
    CHECK(failed.initialize_calls == 1U);
    CHECK(failed.shutdown_calls == 1U);
    CHECK(asteroid_driver_get_info(failed_id, &info));
    CHECK(info.state == ASTEROID_DRIVER_STATE_FAILED);
    CHECK(!asteroid_driver_start(failed_id));

    CHECK(asteroid_driver_unregister(timer_id));
    CHECK(!asteroid_driver_get_info(timer_id, &info));
    CHECK(!asteroid_driver_start(timer_id));
    asteroid_driver_id_t replacement_id = 0U;
    CHECK(asteroid_driver_register(&descriptor, &replacement_id));
    CHECK(replacement_id != timer_id);
    CHECK(!asteroid_driver_get_info(timer_id, &info));

    CHECK(asteroid_driver_unregister(keyboard_id));
    CHECK(asteroid_driver_unregister(mouse_id));
    CHECK(asteroid_driver_unregister(failed_id));
    CHECK(asteroid_driver_unregister(replacement_id));
    CHECK(asteroid_driver_count() == 0U);

    char names[ASTEROID_DRIVER_MAX][ASTEROID_DRIVER_NAME_MAX];
    asteroid_driver_id_t ids[ASTEROID_DRIVER_MAX];
    fake_driver_t capacity_contexts[ASTEROID_DRIVER_MAX] = {0};
    for (uint32_t i = 0; i < ASTEROID_DRIVER_MAX; ++i) {
        (void)snprintf(names[i], sizeof(names[i]), "capacity-%02u", i);
        capacity_contexts[i].initialize_result = true;
        asteroid_driver_descriptor_t capacity_descriptor = {
            names[i], ASTEROID_DRIVER_CLASS_OTHER, NULL, 0U,
            fake_initialize, fake_shutdown, &capacity_contexts[i]
        };
        CHECK(asteroid_driver_register(&capacity_descriptor, &ids[i]));
    }
    CHECK(asteroid_driver_count() == ASTEROID_DRIVER_MAX);
    asteroid_driver_descriptor_t overflow = {
        "capacity-overflow", ASTEROID_DRIVER_CLASS_OTHER, NULL, 0U,
        fake_initialize, fake_shutdown, &timer
    };
    CHECK(!asteroid_driver_register(&overflow, &unused_id));
    for (uint32_t i = 0; i < ASTEROID_DRIVER_MAX; ++i)
        CHECK(asteroid_driver_unregister(ids[i]));
    CHECK(asteroid_driver_count() == 0U);

    puts("DRIVER_MANAGER_TESTS_OK");
    return 0;
}
