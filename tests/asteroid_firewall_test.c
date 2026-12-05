#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <asteroid/ethernet.h>
#include <asteroid/firewall.h>

static void test_ethernet_parse(void) {
    uint8_t frame[64] = {0};
    asteroid_ethernet_frame_t parsed;
    frame[0] = 0x02U; frame[6] = 0x02U;
    frame[12] = 0x08U;
    frame[13] = 0x00U;
    assert(asteroid_ethernet_parse(frame, 60U, &parsed));
    assert(parsed.ether_type == ASTEROID_NET_ETHERTYPE_IPV4);
    assert(parsed.payload_offset == 14U);
    assert(parsed.payload_length == 46U);
    assert(!parsed.tagged);

    frame[12] = 0x81U;
    frame[13] = 0x00U;
    frame[14] = 0x00U;
    frame[15] = 0x2AU;
    frame[16] = 0x08U;
    frame[17] = 0x06U;
    assert(asteroid_ethernet_parse(frame, 60U, &parsed));
    assert(parsed.tagged && parsed.vlan_id == 42U);
    assert(parsed.ether_type == ASTEROID_NET_ETHERTYPE_ARP);
    assert(parsed.payload_offset == 18U);

    assert(!asteroid_ethernet_parse(frame, 17U, &parsed));
    assert(!asteroid_ethernet_parse(frame, 1523U, &parsed));
    assert(!asteroid_ethernet_parse(frame, 60U, 0));
    frame[6] = 0x01U;
    assert(!asteroid_ethernet_parse(frame, 60U, &parsed));
    frame[6] = 0x02U;
    frame[0] = 0U;
    assert(!asteroid_ethernet_parse(frame, 60U, &parsed));
    frame[0] = 0x02U;
    frame[16] = 0x81U;
    frame[17] = 0x00U;
    assert(!asteroid_ethernet_parse(frame, 60U, &parsed));
}

static void test_default_deny_and_rule_order(void) {
    asteroid_ethernet_frame_t frame = {0};
    asteroid_firewall_stats_t stats;
    asteroid_firewall_rule_t rule;
    frame.ether_type = ASTEROID_NET_ETHERTYPE_IPV4;
    frame.payload_offset = 14U;
    frame.payload_length = 46U;

    asteroid_firewall_reset();
    assert(!asteroid_firewall_evaluate(ASTEROID_FIREWALL_INGRESS, &frame));
    assert(asteroid_firewall_add_rule(ASTEROID_FIREWALL_INGRESS,
        ASTEROID_NET_ETHERTYPE_IPV4, ASTEROID_FIREWALL_DROP));
    assert(asteroid_firewall_add_rule(ASTEROID_FIREWALL_INGRESS,
        ASTEROID_NET_ETHERTYPE_IPV4, ASTEROID_FIREWALL_ALLOW));
    assert(!asteroid_firewall_evaluate(ASTEROID_FIREWALL_INGRESS, &frame));
    assert(asteroid_firewall_get_rule(0U, &rule));
    assert(rule.matches == 1U);
    assert(asteroid_firewall_get_rule(1U, &rule));
    assert(rule.matches == 0U);

    asteroid_firewall_reset();
    assert(asteroid_firewall_add_rule(ASTEROID_FIREWALL_INGRESS,
        ASTEROID_NET_ETHERTYPE_IPV4, ASTEROID_FIREWALL_ALLOW));
    assert(asteroid_firewall_evaluate(ASTEROID_FIREWALL_INGRESS, &frame));
    assert(!asteroid_firewall_evaluate(ASTEROID_FIREWALL_EGRESS, &frame));
    asteroid_firewall_get_stats(&stats);
    assert(stats.allowed == 1U && stats.dropped == 1U);
    assert(stats.invalid == 0U);
}

static void test_ipv4_protocol_and_port_rules(void) {
    asteroid_ethernet_frame_t frame = {0};
    asteroid_firewall_packet_info_t info = {
        .ipv4_valid = true,
        .source_ipv4 = 0x0A00002AU,
        .destination_ipv4 = 0xC0A80164U,
        .ip_protocol = 17U,
        .ports_valid = true,
        .source_port = 53000U,
        .destination_port = 53U
    };
    asteroid_firewall_stats_t stats;
    frame.ether_type = ASTEROID_NET_ETHERTYPE_IPV4;
    frame.payload_offset = 14U;
    frame.payload_length = 46U;

    asteroid_firewall_reset();
    assert(asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_INGRESS,
        0x0A000000U, 0xFFFFFF00U, 0xC0A80100U, 0xFFFFFF00U,
        17U, 53000U, 53U, ASTEROID_FIREWALL_ALLOW));
    assert(asteroid_firewall_evaluate_packet(ASTEROID_FIREWALL_INGRESS,
                                              &frame, &info));
    info.destination_port = 443U;
    assert(!asteroid_firewall_evaluate_packet(ASTEROID_FIREWALL_INGRESS,
                                               &frame, &info));
    info.destination_port = 53U;
    info.source_ipv4 = 0x0B00002AU;
    assert(!asteroid_firewall_evaluate_packet(ASTEROID_FIREWALL_INGRESS,
                                               &frame, &info));
    assert(!asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_INGRESS,
        0U, 0U, 0U, 0U, 1U, 100U, 0U, ASTEROID_FIREWALL_ALLOW));
    asteroid_firewall_get_stats(&stats);
    assert(stats.allowed == 1U && stats.dropped == 2U);
}

static void test_invalid_inputs_and_capacity(void) {
    asteroid_ethernet_frame_t frame = {0};
    asteroid_firewall_stats_t stats;
    asteroid_firewall_reset();
    frame.ether_type = ASTEROID_NET_ETHERTYPE_ARP;
    frame.payload_offset = ASTEROID_NET_FRAME_MAX + 1U;
    assert(!asteroid_firewall_evaluate(ASTEROID_FIREWALL_INGRESS, &frame));
    assert(!asteroid_firewall_evaluate((asteroid_firewall_direction_t)9,
                                       &frame));
    assert(!asteroid_firewall_add_rule((asteroid_firewall_direction_t)9,
        0U, ASTEROID_FIREWALL_ALLOW));
    for (uint32_t i = 0; i < ASTEROID_FIREWALL_MAX_RULES; ++i)
        assert(asteroid_firewall_add_rule(ASTEROID_FIREWALL_INGRESS, 0U,
                                          ASTEROID_FIREWALL_DROP));
    assert(!asteroid_firewall_add_rule(ASTEROID_FIREWALL_INGRESS, 0U,
                                       ASTEROID_FIREWALL_DROP));
    asteroid_firewall_rule_t unused_rule;
    assert(!asteroid_firewall_get_rule(ASTEROID_FIREWALL_MAX_RULES, &unused_rule));
    asteroid_firewall_get_stats(&stats);
    assert(stats.invalid == 2U && stats.dropped == 2U);
}

int main(void) {
    test_ethernet_parse();
    test_default_deny_and_rule_order();
    test_ipv4_protocol_and_port_rules();
    test_invalid_inputs_and_capacity();
    puts("ASTEROID firewall and Ethernet tests: PASS");
    return 0;
}
