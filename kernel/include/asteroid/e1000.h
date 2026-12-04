#ifndef ASTEROID_E1000_H
#define ASTEROID_E1000_H

#include <stdbool.h>
#include <stdint.h>
#include <asteroid/pci.h>

#define ASTEROID_E1000_MAX_FRAME_SIZE 2048U

bool asteroid_e1000_init(const asteroid_pci_device_t *device,
                         const asteroid_pci_bar_t *bar);
void asteroid_e1000_shutdown(void);
bool asteroid_e1000_get_mac(uint8_t mac[6]);
bool asteroid_e1000_link_up(void);
bool asteroid_e1000_transmit(const uint8_t *frame, uint32_t length);
bool asteroid_e1000_receive(uint8_t *frame, uint32_t capacity,
                            uint32_t *length_out);

#endif
