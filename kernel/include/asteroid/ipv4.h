#ifndef ASTEROID_IPV4_H
#define ASTEROID_IPV4_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint16_t total_length;
    uint16_t identification;
    uint8_t ttl;
    uint8_t protocol;
    uint8_t source[4];
    uint8_t destination[4];
} asteroid_ipv4_packet_t;

/* Strict initial IPv4 profile: 20-byte header, valid checksum, no fragments,
   nonzero TTL, and a total length bounded by the Ethernet payload. */
bool asteroid_ipv4_parse(const uint8_t *payload, uint32_t length,
                         asteroid_ipv4_packet_t *packet);

#endif
