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
    bool ipv4_valid;
    bool source_address_valid;
    bool arp_probe;
    uint32_t source_ipv4;
    uint32_t destination_ipv4;
    uint8_t ip_protocol;
    bool ports_valid;
    uint16_t source_port;
    uint16_t destination_port;
    uint16_t tcp_flags;
    uint32_t tcp_sequence;
    uint32_t tcp_acknowledgement;
    uint32_t tcp_payload_length;
    uint16_t tcp_window;
    uint64_t now_ticks;
} asteroid_firewall_packet_info_t;

typedef struct {
    asteroid_firewall_direction_t direction;
    uint16_t ether_type;
    asteroid_firewall_action_t action;
    bool match_ipv4;
    uint32_t source_ipv4;
    uint32_t source_mask;
    uint32_t destination_ipv4;
    uint32_t destination_mask;
    uint8_t ip_protocol;
    uint16_t source_port;
    uint16_t destination_port;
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
bool asteroid_firewall_add_ipv4_rule(
    asteroid_firewall_direction_t direction,
    uint32_t source_ipv4, uint32_t source_mask,
    uint32_t destination_ipv4, uint32_t destination_mask,
    uint8_t ip_protocol, uint16_t source_port, uint16_t destination_port,
    asteroid_firewall_action_t action);
bool asteroid_firewall_evaluate_packet(
    asteroid_firewall_direction_t direction,
    const asteroid_ethernet_frame_t *frame,
    const asteroid_firewall_packet_info_t *packet_info);
bool asteroid_firewall_evaluate(asteroid_firewall_direction_t direction,
                                const asteroid_ethernet_frame_t *frame);
uint32_t asteroid_firewall_rule_count(void);
bool asteroid_firewall_get_rule(uint32_t index,
                                asteroid_firewall_rule_t *rule);
void asteroid_firewall_get_stats(asteroid_firewall_stats_t *stats);

#endif
