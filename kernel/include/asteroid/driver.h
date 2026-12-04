#ifndef ASTEROID_DRIVER_H
#define ASTEROID_DRIVER_H

#include <stdbool.h>
#include <stdint.h>

#define ASTEROID_DRIVER_MAX 16U
#define ASTEROID_DRIVER_NAME_MAX 32U
#define ASTEROID_DRIVER_RESOURCE_MAX 8U
#define ASTEROID_DRIVER_RESOURCE_SHARED 0x01U

typedef uint32_t asteroid_driver_id_t;
#define ASTEROID_DRIVER_ID_INVALID 0U

typedef enum {
    ASTEROID_DRIVER_CLASS_PLATFORM = 1,
    ASTEROID_DRIVER_CLASS_TIMER,
    ASTEROID_DRIVER_CLASS_INPUT,
    ASTEROID_DRIVER_CLASS_DISPLAY,
    ASTEROID_DRIVER_CLASS_BLOCK,
    ASTEROID_DRIVER_CLASS_NETWORK,
    ASTEROID_DRIVER_CLASS_SERIAL,
    ASTEROID_DRIVER_CLASS_OTHER
} asteroid_driver_class_t;

typedef enum {
    ASTEROID_DRIVER_RESOURCE_IO_PORT = 1,
    ASTEROID_DRIVER_RESOURCE_MMIO,
    ASTEROID_DRIVER_RESOURCE_IRQ,
    ASTEROID_DRIVER_RESOURCE_DMA
} asteroid_driver_resource_kind_t;

typedef enum {
    ASTEROID_DRIVER_STATE_EMPTY = 0,
    ASTEROID_DRIVER_STATE_REGISTERED,
    ASTEROID_DRIVER_STATE_RUNNING,
    ASTEROID_DRIVER_STATE_STOPPED,
    ASTEROID_DRIVER_STATE_FAILED,
    ASTEROID_DRIVER_STATE_REMOVED
} asteroid_driver_state_t;

typedef struct {
    asteroid_driver_resource_kind_t kind;
    uint64_t start;
    uint64_t length;
    uint32_t flags;
} asteroid_driver_resource_t;

typedef bool (*asteroid_driver_init_fn)(void *context);
typedef void (*asteroid_driver_shutdown_fn)(void *context);

typedef struct {
    const char *name;
    asteroid_driver_class_t driver_class;
    const asteroid_driver_resource_t *resources;
    uint32_t resource_count;
    asteroid_driver_init_fn initialize;
    asteroid_driver_shutdown_fn shutdown;
    void *context;
} asteroid_driver_descriptor_t;

typedef struct {
    asteroid_driver_id_t id;
    char name[ASTEROID_DRIVER_NAME_MAX];
    asteroid_driver_class_t driver_class;
    asteroid_driver_state_t state;
    uint32_t resource_count;
} asteroid_driver_info_t;

/* Kernel-internal bootstrap registry. Calls are serialized by the boot path;
   this is not a user-driver loading interface or an SMP lock. */
bool asteroid_driver_manager_init(void);
bool asteroid_driver_register(const asteroid_driver_descriptor_t *descriptor,
                              asteroid_driver_id_t *driver_id);
bool asteroid_driver_start(asteroid_driver_id_t driver_id);
bool asteroid_driver_stop(asteroid_driver_id_t driver_id);
bool asteroid_driver_unregister(asteroid_driver_id_t driver_id);
bool asteroid_driver_get_info(asteroid_driver_id_t driver_id,
                              asteroid_driver_info_t *info);
void asteroid_driver_shutdown_all(void);
uint32_t asteroid_driver_count(void);
uint32_t asteroid_driver_running_count(void);

#endif
