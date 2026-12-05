#include <asteroid/firewall.h>

static asteroid_firewall_rule_t rules[ASTEROID_FIREWALL_MAX_RULES];
static uint32_t rules_used;
static asteroid_firewall_stats_t statistics;

static void increment_saturating(uint64_t *value) {
    if (*value != UINT64_MAX) ++*value;
}

void asteroid_firewall_reset(void) {
    for (uint32_t i = 0; i < ASTEROID_FIREWALL_MAX_RULES; ++i) {
        rules[i].direction = 0;
        rules[i].ether_type = 0U;
        rules[i].action = ASTEROID_FIREWALL_DROP;
        rules[i].matches = 0U;
    }
    rules_used = 0U;
    statistics.allowed = 0U;
    statistics.dropped = 0U;
    statistics.invalid = 0U;
}

bool asteroid_firewall_add_rule(asteroid_firewall_direction_t direction,
                                uint16_t ether_type,
                                asteroid_firewall_action_t action) {
    if ((direction != ASTEROID_FIREWALL_INGRESS &&
         direction != ASTEROID_FIREWALL_EGRESS) ||
        (action != ASTEROID_FIREWALL_DROP &&
         action != ASTEROID_FIREWALL_ALLOW) ||
        rules_used >= ASTEROID_FIREWALL_MAX_RULES) return false;

    asteroid_firewall_rule_t *rule = &rules[rules_used++];
    rule->direction = direction;
    rule->ether_type = ether_type;
    rule->action = action;
    rule->matches = 0U;
    return true;
}

bool asteroid_firewall_evaluate(asteroid_firewall_direction_t direction,
                                const asteroid_ethernet_frame_t *frame) {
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

        increment_saturating(&rule->matches);
        if (rule->action == ASTEROID_FIREWALL_ALLOW) {
            increment_saturating(&statistics.allowed);
            return true;
        }
        increment_saturating(&statistics.dropped);
        return false;
    }

    /* No matching rule means deny. There is deliberately no implicit
       trusted-network or loopback exception in the initial policy engine. */
    increment_saturating(&statistics.dropped);
    return false;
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
