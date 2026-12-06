#ifndef ASTEROID_NET_H
#define ASTEROID_NET_H

#include <stdbool.h>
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
    uint64_t icmp_echo_replies;
    uint64_t udp_delivered;
    uint64_t udp_endpoint_dropped;
    uint64_t nonlocal_dropped;
    uint64_t arp_conflicts;
    uint64_t arp_unsolicited;
} asteroid_net_stats_t;

/* Configure one local IPv4 interface. This initial implementation is
   single-interface, IPv4-only, and does not provide a router/default gateway. */
bool asteroid_net_init(const uint8_t mac[6], const uint8_t ipv4[4],
                       const uint8_t netmask[4]);
bool asteroid_net_get_ipv4(uint8_t ipv4[4], uint8_t netmask[4]);
/* Returns a non-expired neighbor mapping; expired entries are invalidated. */
bool asteroid_net_arp_lookup(const uint8_t address[4], uint8_t mac[6]);
void asteroid_net_arp_cache_flush(void);

/* Polls a bounded number of frames from the kernel-owned E1000 RX ring.
   All ingress is parsed and filtered before ARP/IPv4 local delivery. */
uint32_t asteroid_net_poll(void);

/* Sends a complete Ethernet frame only after ASTEROID egress policy allows it. */
int asteroid_net_send(const uint8_t *frame, uint32_t length);

/* Sends one IPv4 UDP datagram. Returns -11 after emitting ARP when the
   neighbor is not cached, -101 when outside the configured subnet, and
   -13 when policy/device transmission rejects the packet. */
int32_t asteroid_net_arp_request(uint32_t destination_ipv4);

int32_t asteroid_net_udp_send(uint16_t source_port, uint32_t destination_ipv4,
                              uint16_t destination_port,
                              const uint8_t *payload, uint32_t payload_length);

int32_t asteroid_net_send_ipv4(const uint8_t destination_mac[6],
                                const uint8_t destination_ip[4],
                                uint8_t protocol, const uint8_t *payload,
                                uint32_t payload_length);
void asteroid_net_get_stats(asteroid_net_stats_t *stats);

#endif
