#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <asteroid/net_guard.h>

static asteroid_ethernet_frame_t ipv4_frame(void) {
    asteroid_ethernet_frame_t f = {0};
    f.ether_type = ASTEROID_NET_ETHERTYPE_IPV4;
    return f;
}

static asteroid_firewall_packet_info_t valid_packet(uint64_t now) {
    return (asteroid_firewall_packet_info_t){
        .ipv4_valid = true,
        .source_address_valid = true,
        .source_ipv4 = 0x0A000001U,
        .destination_ipv4 = 0x0A000002U,
        .ip_protocol = 17U,
        .ports_valid = true,
        .source_port = 50000U,
        .destination_port = 53U,
        .now_ticks = now
    };
}

static void test_address_validation(void) {
    asteroid_net_guard_reset();
    asteroid_ethernet_frame_t frame = ipv4_frame();
    asteroid_firewall_packet_info_t p = valid_packet(0U);
    assert(asteroid_net_guard_validate(&frame, &p));

    const uint32_t invalid[] = {
        0x00000000U, 0x00000001U, 0x7F000001U,
        0xE0000001U, 0xF0000001U, 0xFFFFFFFFU
    };
    for (uint32_t i = 0; i < sizeof(invalid)/sizeof(invalid[0]); ++i) {
        p.source_ipv4 = invalid[i];
        assert(!asteroid_net_guard_validate(&frame, &p));
    }
    p.source_ipv4 = 0x0A000001U;
    p.destination_ipv4 = 0xE0000001U;
    assert(!asteroid_net_guard_validate(&frame, &p));
    p.destination_ipv4 = 0x0A000002U;
    p.source_address_valid = false;
    assert(!asteroid_net_guard_validate(&frame, &p));
}

static void test_interface_subnet_validation(void) {
    asteroid_net_guard_reset();
    const uint8_t local[4] = {10U,0U,0U,1U};
    const uint8_t mask[4] = {255U,255U,255U,0U};
    assert(asteroid_net_guard_configure_ipv4(local, mask));
    asteroid_ethernet_frame_t frame = ipv4_frame();
    asteroid_firewall_packet_info_t p = valid_packet(1U);
    assert(asteroid_net_guard_validate(&frame, &p));
    p.source_ipv4 = 0xC0A80102U;
    assert(!asteroid_net_guard_validate(&frame, &p));
    p.source_ipv4 = 0x0A000000U;
    assert(!asteroid_net_guard_validate(&frame, &p));
    p.source_ipv4 = 0x0A000001U;
    p.source_ipv4 = 0x0A000001U;
    p.destination_ipv4 = 0xC0A80101U;
    assert(!asteroid_net_guard_validate(&frame, &p));
    p.destination_ipv4 = 0x0A0000FFU;
    assert(!asteroid_net_guard_validate(&frame, &p));
    p.destination_ipv4 = 0x0A000002U;
    const uint8_t bad_mask[4] = {255U,0U,255U,0U};
    assert(!asteroid_net_guard_configure_ipv4(local, bad_mask));
}

static void test_arp_probe_rules(void) {
    asteroid_net_guard_reset();
    asteroid_ethernet_frame_t frame = {0};
    frame.ether_type = ASTEROID_NET_ETHERTYPE_ARP;
    asteroid_firewall_packet_info_t p = {
        .source_address_valid = true,
        .arp_probe = true,
        .source_ipv4 = 0U,
        .destination_ipv4 = 0x0A000001U
    };
    assert(asteroid_net_guard_validate(&frame, &p));
    p.arp_probe = false;
    assert(!asteroid_net_guard_validate(&frame, &p));
    p.source_ipv4 = 0x0A000002U;
    assert(asteroid_net_guard_validate(&frame, &p));
    p.destination_ipv4 = 0U;
    assert(!asteroid_net_guard_validate(&frame, &p));
    p.destination_ipv4 = 0xFFFFFFFFU;
    assert(!asteroid_net_guard_validate(&frame, &p));
}

static void test_token_bucket_and_refill(void) {
    asteroid_net_guard_reset();
    asteroid_firewall_packet_info_t p = valid_packet(10U);
    for (uint32_t i = 0; i < 256U; ++i)
        assert(asteroid_net_guard_rate_limit(ASTEROID_FIREWALL_INGRESS, &p));
    assert(!asteroid_net_guard_rate_limit(ASTEROID_FIREWALL_INGRESS, &p));

    p.now_ticks = 11U;
    for (uint32_t i = 0; i < 4U; ++i)
        assert(asteroid_net_guard_rate_limit(ASTEROID_FIREWALL_INGRESS, &p));
    assert(!asteroid_net_guard_rate_limit(ASTEROID_FIREWALL_INGRESS, &p));

    p.ip_protocol = 6U;
    assert(asteroid_net_guard_rate_limit(ASTEROID_FIREWALL_INGRESS, &p));
    assert(asteroid_net_guard_rate_limit(ASTEROID_FIREWALL_EGRESS, &p));

    asteroid_net_guard_stats_t stats;
    asteroid_net_guard_get_stats(&stats);
    assert(stats.rate_limited == 2U);
}

static void test_arp_rate_limit(void) {
    asteroid_net_guard_reset();
    asteroid_firewall_packet_info_t arp = {
        .ipv4_valid = false,
        .source_address_valid = true,
        .source_ipv4 = 0U,
        .now_ticks = 5U
    };
    for (uint32_t i = 0; i < 256U; ++i)
        assert(asteroid_net_guard_rate_limit(ASTEROID_FIREWALL_INGRESS, &arp));
    assert(!asteroid_net_guard_rate_limit(ASTEROID_FIREWALL_INGRESS, &arp));
    arp.source_ipv4 = 0x0A000002U;
    assert(asteroid_net_guard_rate_limit(ASTEROID_FIREWALL_INGRESS, &arp));
}

static void test_fixed_bucket_capacity_and_expiry(void) {
    asteroid_net_guard_reset();
    asteroid_firewall_packet_info_t p = valid_packet(1U);
    for (uint32_t i = 0; i < 64U; ++i) {
        p.source_ipv4 = 0x0A000001U + i;
        assert(asteroid_net_guard_rate_limit(ASTEROID_FIREWALL_INGRESS, &p));
    }
    p.source_ipv4 = 0x0A000100U;
    assert(!asteroid_net_guard_rate_limit(ASTEROID_FIREWALL_INGRESS, &p));
    p.now_ticks = 6001U;
    assert(asteroid_net_guard_rate_limit(ASTEROID_FIREWALL_INGRESS, &p));

    asteroid_net_guard_stats_t stats;
    asteroid_net_guard_get_stats(&stats);
    assert(stats.bucket_exhausted == 1U);
}

int main(void) {
    test_address_validation();
    test_interface_subnet_validation();
    test_arp_probe_rules();
    test_token_bucket_and_refill();
    test_arp_rate_limit();
    test_fixed_bucket_capacity_and_expiry();
    puts("ASTEROID anti-spoof and rate-limit tests: PASS");
    return 0;
}
