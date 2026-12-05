#ifndef ASTEROID_ETHERNET_H
#define ASTEROID_ETHERNET_H

#include <stdbool.h>
#include <stdint.h>

#define ASTEROID_NET_ETHERNET_HEADER_SIZE 14U
#define ASTEROID_NET_VLAN_HEADER_SIZE 18U
#define ASTEROID_NET_FRAME_MAX 1522U
#define ASTEROID_NET_ETHERTYPE_IPV4 0x0800U
#define ASTEROID_NET_ETHERTYPE_ARP 0x0806U
#define ASTEROID_NET_ETHERTYPE_VLAN 0x8100U
#define ASTEROID_NET_ETHERTYPE_QINQ 0x88A8U

typedef struct {
    uint8_t destination[6];
    uint8_t source[6];
    uint16_t ether_type;
    uint16_t vlan_id;
    uint32_t payload_offset;
    uint32_t payload_length;
    bool tagged;
} asteroid_ethernet_frame_t;

/* Parses Ethernet II and one 802.1Q tag. Rejects truncation, oversized
   frames, stacked VLAN tags, and unsupported length-style headers. */
bool asteroid_ethernet_parse(const uint8_t *frame, uint32_t length,
                             asteroid_ethernet_frame_t *parsed);

#endif
