#ifndef ASTEROID_ICMP_H
#define ASTEROID_ICMP_H

#include <stdbool.h>
#include <stdint.h>
#include <asteroid/ipv4.h>

typedef struct {
    uint8_t type;
    uint8_t code;
    uint16_t identifier;
    uint16_t sequence;
    uint32_t payload_length;
} asteroid_icmp_echo_t;

/* Initial ICMPv4 profile accepts only checksum-valid Echo Request/Reply. */
bool asteroid_icmp_parse_echo(const uint8_t *payload, uint32_t length,
                              const asteroid_ipv4_packet_t *ipv4,
                              asteroid_icmp_echo_t *packet);

#endif
