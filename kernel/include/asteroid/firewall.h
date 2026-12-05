#ifndef ASTEROID_FIREWALL_H
#define ASTEROID_FIREWALL_H

#include <stdbool.h>
#include <stdint.h>
#include <asteroid/ethernet.h>

#define ASTEROID_FIREWALL_MAX_RULES 32U
#define ASTEROID_FIREWALL_ANY_ETHERTYPE 0U

typedef enum {
    ASTEROID_FIREWALL_INGRESS = 1,
    ASTEROID_FIREWALL_EGRESS = 2
} asteroid_firewall_direction_t;

typedef enum {
    ASTEROID_FIREWALL_DROP = 0,
    ASTEROID_FIREWALL_ALLOW = 1
} asteroid_firewall_action_t;

typedef struct {
    asteroid_firewall_direction_t direction;
    uint16_t ether_type;
    asteroid_firewall_action_t action;
    uint64_t matches;
} asteroid_firewall_rule_t;

typedef struct {
    uint64_t allowed;
    uint64_t dropped;
    uint64_t invalid;
} asteroid_firewall_stats_t;

void asteroid_firewall_reset(void);
bool asteroid_firewall_add_rule(asteroid_firewall_direction_t direction,
                                uint16_t ether_type,
                                asteroid_firewall_action_t action);
bool asteroid_firewall_evaluate(asteroid_firewall_direction_t direction,
                                const asteroid_ethernet_frame_t *frame);
uint32_t asteroid_firewall_rule_count(void);
bool asteroid_firewall_get_rule(uint32_t index,
                                asteroid_firewall_rule_t *rule);
void asteroid_firewall_get_stats(asteroid_firewall_stats_t *stats);

#endif
