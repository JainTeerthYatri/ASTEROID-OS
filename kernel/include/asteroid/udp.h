#ifndef ASTEROID_UDP_H
#define ASTEROID_UDP_H

#include <stdbool.h>
#include <stdint.h>
#include <asteroid/ipv4.h>

typedef struct {
    uint16_t source_port;
    uint16_t destination_port;
    uint16_t length;
    uint16_t checksum;
} asteroid_udp_packet_t;

bool asteroid_udp_parse(const uint8_t *payload, uint32_t length,
                        const asteroid_ipv4_packet_t *ipv4,
                        asteroid_udp_packet_t *packet);

#endif
