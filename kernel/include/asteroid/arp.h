#ifndef ASTEROID_ARP_H
#define ASTEROID_ARP_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint16_t operation;
    uint8_t sender_hardware[6];
    uint8_t sender_protocol[4];
    uint8_t target_hardware[6];
    uint8_t target_protocol[4];
} asteroid_arp_packet_t;

/* Ethernet/IPv4 ARP only: Ethernet hardware, IPv4 protocol, 6/4 byte
   addresses, request/reply operations, and source-MAC consistency. */
bool asteroid_arp_parse(const uint8_t *payload, uint32_t length,
                        const uint8_t ethernet_source[6],
                        asteroid_arp_packet_t *packet);

#endif
