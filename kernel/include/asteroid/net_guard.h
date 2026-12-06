#ifndef ASTEROID_NET_GUARD_H
#define ASTEROID_NET_GUARD_H

#include <stdbool.h>
#include <stdint.h>
#include <asteroid/ethernet.h>
#include <asteroid/firewall.h>

typedef struct {
    uint64_t spoof_dropped;
    uint64_t rate_limited;
    uint64_t bucket_exhausted;
} asteroid_net_guard_stats_t;

void asteroid_net_guard_reset(void);
/* Configure the single local IPv4 interface used by this no-router profile. */
bool asteroid_net_guard_configure_ipv4(const uint8_t local_ipv4[4],
                                       const uint8_t netmask[4]);
/* Validates source/destination address classes after protocol parsing. */
bool asteroid_net_guard_validate(
    const asteroid_ethernet_frame_t *frame,
    const asteroid_firewall_packet_info_t *packet);
/* Per-source/protocol/direction token bucket; called only for policy-eligible
   IPv4 traffic. Exhaustion fails closed. */
bool asteroid_net_guard_rate_limit(
    asteroid_firewall_direction_t direction,
    const asteroid_firewall_packet_info_t *packet);
void asteroid_net_guard_get_stats(asteroid_net_guard_stats_t *stats);

#endif
