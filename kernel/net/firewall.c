#include <asteroid/firewall.h>
#include <asteroid/conntrack.h>
#include <asteroid/net_guard.h>

static asteroid_firewall_rule_t rules[ASTEROID_FIREWALL_MAX_RULES];
static uint32_t rules_used;
static asteroid_firewall_stats_t statistics;

static void increment_saturating(uint64_t *value) {
    if (*value != UINT64_MAX) ++*value;
}

static bool valid_direction_action(asteroid_firewall_direction_t direction,
                                   asteroid_firewall_action_t action) {
    return (direction == ASTEROID_FIREWALL_INGRESS ||
            direction == ASTEROID_FIREWALL_EGRESS) &&
           (action == ASTEROID_FIREWALL_DROP ||
            action == ASTEROID_FIREWALL_ALLOW);
}

void asteroid_firewall_reset(void) {
    for (uint32_t i = 0; i < ASTEROID_FIREWALL_MAX_RULES; ++i)
        rules[i] = (asteroid_firewall_rule_t){0};
    rules_used = 0U;
    statistics.allowed = 0U;
    statistics.dropped = 0U;
    statistics.invalid = 0U;
    asteroid_conntrack_reset();
    asteroid_net_guard_reset();
}

bool asteroid_firewall_add_rule(asteroid_firewall_direction_t direction,
                                uint16_t ether_type,
                                asteroid_firewall_action_t action) {
    if (!valid_direction_action(direction, action) ||
        rules_used >= ASTEROID_FIREWALL_MAX_RULES) return false;

    asteroid_firewall_rule_t *rule = &rules[rules_used++];
    *rule = (asteroid_firewall_rule_t){
        .direction = direction,
        .ether_type = ether_type,
        .action = action
    };
    return true;
}

bool asteroid_firewall_add_ipv4_rule(
    asteroid_firewall_direction_t direction,
    uint32_t source_ipv4, uint32_t source_mask,
    uint32_t destination_ipv4, uint32_t destination_mask,
    uint8_t ip_protocol, uint16_t source_port, uint16_t destination_port,
    asteroid_firewall_action_t action) {
    if (!valid_direction_action(direction, action) ||
        rules_used >= ASTEROID_FIREWALL_MAX_RULES ||
        ((source_port != 0U || destination_port != 0U) &&
         ip_protocol != 6U && ip_protocol != 17U)) return false;

    asteroid_firewall_rule_t *rule = &rules[rules_used++];
    *rule = (asteroid_firewall_rule_t){
        .direction = direction,
        .ether_type = ASTEROID_NET_ETHERTYPE_IPV4,
        .action = action,
        .match_ipv4 = true,
        .source_ipv4 = source_ipv4,
        .source_mask = source_mask,
        .destination_ipv4 = destination_ipv4,
        .destination_mask = destination_mask,
        .ip_protocol = ip_protocol,
        .source_port = source_port,
        .destination_port = destination_port
    };
    return true;
}

bool asteroid_firewall_evaluate_packet(
    asteroid_firewall_direction_t direction,
    const asteroid_ethernet_frame_t *frame,
    const asteroid_firewall_packet_info_t *packet_info) {
    if ((direction != ASTEROID_FIREWALL_INGRESS &&
         direction != ASTEROID_FIREWALL_EGRESS) || frame == 0 ||
        frame->payload_offset > ASTEROID_NET_FRAME_MAX ||
        frame->payload_length > ASTEROID_NET_FRAME_MAX -
                                frame->payload_offset) {
        increment_saturating(&statistics.invalid);
        increment_saturating(&statistics.dropped);
        return false;
    }

    for (uint32_t i = 0; i < rules_used; ++i) {
        asteroid_firewall_rule_t *rule = &rules[i];
        if (rule->direction != direction ||
            (rule->ether_type != ASTEROID_FIREWALL_ANY_ETHERTYPE &&
             rule->ether_type != frame->ether_type)) continue;

        if (rule->match_ipv4) {
            if (packet_info == 0 || !packet_info->ipv4_valid ||
                (packet_info->source_ipv4 & rule->source_mask) !=
                    (rule->source_ipv4 & rule->source_mask) ||
                (packet_info->destination_ipv4 & rule->destination_mask) !=
                    (rule->destination_ipv4 & rule->destination_mask) ||
                (rule->ip_protocol != 0U &&
                 packet_info->ip_protocol != rule->ip_protocol)) continue;
            if ((rule->source_port != 0U ||
                 rule->destination_port != 0U) &&
                (!packet_info->ports_valid ||
                 (rule->source_port != 0U &&
                  packet_info->source_port != rule->source_port) ||
                 (rule->destination_port != 0U &&
                  packet_info->destination_port != rule->destination_port)))
                continue;
        }

        increment_saturating(&rule->matches);
        if (rule->action == ASTEROID_FIREWALL_DROP) {
            increment_saturating(&statistics.dropped);
            return false;
        }
        if (!asteroid_net_guard_rate_limit(direction, packet_info)) {
            increment_saturating(&statistics.dropped);
            return false;
        }
        asteroid_conntrack_result_t tracked = asteroid_conntrack_process(
            direction, packet_info, true);
        if (tracked == ASTEROID_CONNTRACK_DROP) {
            increment_saturating(&statistics.dropped);
            return false;
        }
        increment_saturating(&statistics.allowed);
        return true;
    }

    /* An existing, valid connection may pass without a new static allow
       rule. No unmatched packet can create state: creation requires an
       explicit ALLOW rule above. */
    if (asteroid_conntrack_process(direction, packet_info, false) ==
        ASTEROID_CONNTRACK_ALLOW) {
        if (!asteroid_net_guard_rate_limit(direction, packet_info)) {
            increment_saturating(&statistics.dropped);
            return false;
        }
        increment_saturating(&statistics.allowed);
        return true;
    }
    increment_saturating(&statistics.dropped);
    return false;
}

bool asteroid_firewall_evaluate(asteroid_firewall_direction_t direction,
                                const asteroid_ethernet_frame_t *frame) {
    return asteroid_firewall_evaluate_packet(direction, frame, 0);
}

uint32_t asteroid_firewall_rule_count(void) {
    return rules_used;
}

bool asteroid_firewall_get_rule(uint32_t index,
                                asteroid_firewall_rule_t *rule) {
    if (rule == 0 || index >= rules_used) return false;
    *rule = rules[index];
    return true;
}

void asteroid_firewall_get_stats(asteroid_firewall_stats_t *stats) {
    if (stats == 0) return;
    *stats = statistics;
}
