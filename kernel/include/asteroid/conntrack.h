#ifndef ASTEROID_CONNTRACK_H
#define ASTEROID_CONNTRACK_H

#include <stdbool.h>
#include <stdint.h>
#include <asteroid/firewall.h>

#define ASTEROID_CONNTRACK_MAX 64U

typedef enum {
    ASTEROID_CONNTRACK_NOT_TRACKED = 0,
    ASTEROID_CONNTRACK_ALLOW = 1,
    ASTEROID_CONNTRACK_DROP = 2
} asteroid_conntrack_result_t;

void asteroid_conntrack_reset(void);
/* Applies a fixed-capacity, direction-aware UDP/TCP connection table.
   policy_allow is true only when an explicit firewall rule matched ALLOW. */
asteroid_conntrack_result_t asteroid_conntrack_process(
    asteroid_firewall_direction_t direction,
    const asteroid_firewall_packet_info_t *packet,
    bool policy_allow);
uint32_t asteroid_conntrack_count(void);

#endif
