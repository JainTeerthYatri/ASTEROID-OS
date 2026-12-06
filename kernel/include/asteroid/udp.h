#ifndef ASTEROID_UDP_H
#define ASTEROID_UDP_H

#include <stdbool.h>
#include <stdint.h>
#include <asteroid/ipv4.h>

#define ASTEROID_UDP_ENDPOINT_CAPACITY 16U

typedef struct {
    uint16_t source_port;
    uint16_t destination_port;
    uint16_t length;
    uint16_t checksum;
} asteroid_udp_packet_t;

typedef void (*asteroid_udp_receive_fn)(uint32_t source_ipv4,
                                        uint16_t source_port,
                                        const uint8_t *payload,
                                        uint32_t payload_length,
                                        void *context);

bool asteroid_udp_parse(const uint8_t *payload, uint32_t length,
                        const asteroid_ipv4_packet_t *ipv4,
                        asteroid_udp_packet_t *packet);
/* Kernel-only endpoint registration. Ports are unique and capacity is fixed. */
bool asteroid_udp_bind(uint16_t port, asteroid_udp_receive_fn receive,
                       void *context);
bool asteroid_udp_unbind(uint16_t port);
bool asteroid_udp_deliver(const uint8_t source_ipv4[4],
                          uint16_t source_port, uint16_t destination_port,
                          const uint8_t *payload, uint32_t payload_length);

#endif
