#ifndef ASTEROID_NETBUF_H
#define ASTEROID_NETBUF_H

#include <stdbool.h>
#include <stdint.h>
#include <asteroid/ethernet.h>

#define ASTEROID_NETBUF_COUNT 8U

typedef struct {
    uint16_t slot;
    uint16_t generation;
} asteroid_netbuf_handle_t;

#define ASTEROID_NETBUF_INVALID ((asteroid_netbuf_handle_t){UINT16_MAX, 0U})

void asteroid_netbuf_init(void);
bool asteroid_netbuf_acquire(asteroid_netbuf_handle_t *handle);
bool asteroid_netbuf_data(asteroid_netbuf_handle_t handle,
                          uint8_t **data_out, uint32_t *capacity_out);
bool asteroid_netbuf_set_length(asteroid_netbuf_handle_t handle,
                                uint32_t length);
bool asteroid_netbuf_get_length(asteroid_netbuf_handle_t handle,
                                uint32_t *length_out);
bool asteroid_netbuf_release(asteroid_netbuf_handle_t handle);
uint32_t asteroid_netbuf_in_use(void);

#endif
