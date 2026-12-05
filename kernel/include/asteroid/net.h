#ifndef ASTEROID_NET_H
#define ASTEROID_NET_H

#include <stdint.h>

#define ASTEROID_NET_POLL_BUDGET 8U

typedef struct {
    uint64_t received;
    uint64_t malformed;
    uint64_t firewall_dropped;
    uint64_t spoof_dropped;
    uint64_t policy_allowed_unhandled;
    uint64_t arp_valid;
    uint64_t ipv4_valid;
    uint64_t udp_valid;
    uint64_t icmp_echo_valid;
    uint64_t tcp_valid;
    uint64_t malformed_network;
    uint64_t malformed_transport;
    uint64_t transmitted;
    uint64_t transmit_dropped;
    uint64_t transmit_errors;
    uint64_t buffer_exhausted;
} asteroid_net_stats_t;

/* Polls a bounded number of frames from the kernel-owned E1000 RX ring.
   No protocol consumer exists yet: policy-allowed frames are counted and
   discarded until ARP/IPv4 dispatch is implemented. */
uint32_t asteroid_net_poll(void);

/* Sends a complete Ethernet frame only after ASTEROID egress policy allows it. */
int asteroid_net_send(const uint8_t *frame, uint32_t length);

void asteroid_net_get_stats(asteroid_net_stats_t *stats);

#endif
