#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <asteroid/conntrack.h>

static asteroid_firewall_packet_info_t packet(
    uint8_t protocol, uint32_t src, uint32_t dst,
    uint16_t sport, uint16_t dport, uint16_t flags,
    uint32_t seq, uint32_t ack, uint64_t now) {
    asteroid_firewall_packet_info_t p = {
        .ipv4_valid = true,
        .source_ipv4 = src,
        .destination_ipv4 = dst,
        .ip_protocol = protocol,
        .ports_valid = true,
        .source_port = sport,
        .destination_port = dport,
        .tcp_flags = flags,
        .tcp_sequence = seq,
        .tcp_acknowledgement = ack,
        .tcp_window = 4096U,
        .now_ticks = now
    };
    return p;
}

static void test_udp_reverse_and_expiry(void) {
    asteroid_conntrack_reset();
    asteroid_firewall_packet_info_t out = packet(
        17U, 0x0A000002U, 0x08080808U, 53000U, 53U, 0U, 0U, 0U, 100U);
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_EGRESS,
        &out, true) == ASTEROID_CONNTRACK_ALLOW);
    assert(asteroid_conntrack_count() == 1U);

    asteroid_firewall_packet_info_t in = packet(
        17U, 0x08080808U, 0x0A000002U, 53U, 53000U, 0U, 0U, 0U, 200U);
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_INGRESS,
        &in, false) == ASTEROID_CONNTRACK_ALLOW);

    in.source_port = 54U;
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_INGRESS,
        &in, false) == ASTEROID_CONNTRACK_NOT_TRACKED);

    in.source_port = 53U;
    in.now_ticks = 3201U;
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_INGRESS,
        &in, false) == ASTEROID_CONNTRACK_NOT_TRACKED);
    assert(asteroid_conntrack_count() == 0U);
}

static void test_tcp_handshake_and_teardown(void) {
    asteroid_conntrack_reset();
    asteroid_firewall_packet_info_t syn = packet(
        6U, 0x0A000002U, 0x0A000001U, 40000U, 443U, 0x002U,
        100U, 0U, 10U);
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_EGRESS,
        &syn, true) == ASTEROID_CONNTRACK_ALLOW);

    asteroid_firewall_packet_info_t synack = packet(
        6U, 0x0A000001U, 0x0A000002U, 443U, 40000U, 0x012U,
        700U, 101U, 11U);
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_INGRESS,
        &synack, false) == ASTEROID_CONNTRACK_ALLOW);

    asteroid_firewall_packet_info_t ack = packet(
        6U, 0x0A000002U, 0x0A000001U, 40000U, 443U, 0x010U,
        101U, 701U, 12U);
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_EGRESS,
        &ack, false) == ASTEROID_CONNTRACK_ALLOW);

    asteroid_firewall_packet_info_t data = packet(
        6U, 0x0A000001U, 0x0A000002U, 443U, 40000U, 0x018U,
        701U, 101U, 13U);
    data.tcp_payload_length = 4U;
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_INGRESS,
        &data, false) == ASTEROID_CONNTRACK_ALLOW);
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_INGRESS,
        &data, false) == ASTEROID_CONNTRACK_ALLOW);
    data.tcp_sequence = 705U + 4095U;
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_INGRESS,
        &data, false) == ASTEROID_CONNTRACK_DROP);
    data.tcp_payload_length = 0U;
    data.tcp_sequence = 705U;
    data.tcp_flags = 0x010U;
    data.tcp_acknowledgement = 5101U;
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_INGRESS,
        &data, false) == ASTEROID_CONNTRACK_DROP);
    data.tcp_acknowledgement = 101U;
    data.tcp_sequence = 5705U;
    data.tcp_flags = 0x004U;
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_INGRESS,
        &data, false) == ASTEROID_CONNTRACK_DROP);
    data.tcp_sequence = 705U;
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_INGRESS,
        &data, false) == ASTEROID_CONNTRACK_ALLOW);
    assert(asteroid_conntrack_count() == 0U);
}

static void test_tcp_handshake_reset_cleanup(void) {
    asteroid_conntrack_reset();
    asteroid_firewall_packet_info_t syn = packet(
        6U, 0x0A000002U, 0x0A000001U, 41000U, 443U, 0x002U,
        300U, 0U, 20U);
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_EGRESS,
        &syn, true) == ASTEROID_CONNTRACK_ALLOW);
    asteroid_firewall_packet_info_t refused = packet(
        6U, 0x0A000001U, 0x0A000002U, 443U, 41000U, 0x014U,
        900U, 301U, 21U);
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_INGRESS,
        &refused, false) == ASTEROID_CONNTRACK_ALLOW);
    assert(asteroid_conntrack_count() == 0U);

    syn.now_ticks = 30U;
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_EGRESS,
        &syn, true) == ASTEROID_CONNTRACK_ALLOW);
    asteroid_firewall_packet_info_t synack = packet(
        6U, 0x0A000001U, 0x0A000002U, 443U, 41000U, 0x012U,
        900U, 301U, 31U);
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_INGRESS,
        &synack, false) == ASTEROID_CONNTRACK_ALLOW);
    asteroid_firewall_packet_info_t client_reset = packet(
        6U, 0x0A000002U, 0x0A000001U, 41000U, 443U, 0x014U,
        301U, 901U, 32U);
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_EGRESS,
        &client_reset, false) == ASTEROID_CONNTRACK_ALLOW);
    assert(asteroid_conntrack_count() == 0U);
}

static void test_untracked_tcp_and_invalid_metadata(void) {
    asteroid_conntrack_reset();
    asteroid_firewall_packet_info_t ack = packet(
        6U, 0xC0A80102U, 0xC0A80101U, 50000U, 80U, 0x010U,
        5U, 7U, 1U);
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_EGRESS,
        &ack, true) == ASTEROID_CONNTRACK_DROP);
    ack.ports_valid = false;
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_EGRESS,
        &ack, true) == ASTEROID_CONNTRACK_DROP);
    ack.ip_protocol = 1U;
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_EGRESS,
        &ack, true) == ASTEROID_CONNTRACK_NOT_TRACKED);
    assert(asteroid_conntrack_count() == 0U);
}

static void test_fixed_capacity_fails_closed(void) {
    asteroid_conntrack_reset();
    for (uint32_t i = 0; i < ASTEROID_CONNTRACK_MAX; ++i) {
        asteroid_firewall_packet_info_t udp = packet(
            17U, 0x0A000001U, 0x0A000002U,
            (uint16_t)(1000U + i), 9000U, 0U, 0U, 0U, 5U);
        assert(asteroid_conntrack_process(ASTEROID_FIREWALL_EGRESS,
            &udp, true) == ASTEROID_CONNTRACK_ALLOW);
    }
    assert(asteroid_conntrack_count() == ASTEROID_CONNTRACK_MAX);
    asteroid_firewall_packet_info_t overflow = packet(
        17U, 0x0A000001U, 0x0A000002U, 60000U, 9000U, 0U, 0U, 0U, 6U);
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_EGRESS,
        &overflow, true) == ASTEROID_CONNTRACK_DROP);
    assert(asteroid_conntrack_count() == ASTEROID_CONNTRACK_MAX);
}

static void test_tcp_rejects_data_after_fin(void) {
    asteroid_conntrack_reset();
    asteroid_firewall_packet_info_t syn = packet(
        6U, 0x0A000002U, 0x0A000001U, 42000U, 443U, 0x002U,
        100U, 0U, 40U);
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_EGRESS,
        &syn, true) == ASTEROID_CONNTRACK_ALLOW);
    asteroid_firewall_packet_info_t synack = packet(
        6U, 0x0A000001U, 0x0A000002U, 443U, 42000U, 0x012U,
        700U, 101U, 41U);
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_INGRESS,
        &synack, false) == ASTEROID_CONNTRACK_ALLOW);
    asteroid_firewall_packet_info_t ack = packet(
        6U, 0x0A000002U, 0x0A000001U, 42000U, 443U, 0x010U,
        101U, 701U, 42U);
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_EGRESS,
        &ack, false) == ASTEROID_CONNTRACK_ALLOW);

    asteroid_firewall_packet_info_t fin = packet(
        6U, 0x0A000002U, 0x0A000001U, 42000U, 443U, 0x011U,
        101U, 701U, 43U);
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_EGRESS,
        &fin, false) == ASTEROID_CONNTRACK_ALLOW);
    fin.tcp_flags = 0x010U;
    fin.tcp_sequence = 102U;
    fin.tcp_payload_length = 1U;
    fin.now_ticks = 44U;
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_EGRESS,
        &fin, false) == ASTEROID_CONNTRACK_DROP);

    fin.tcp_payload_length = 0U;
    fin.tcp_sequence = 101U;
    fin.tcp_flags = 0x011U;
    fin.now_ticks = 45U;
    assert(asteroid_conntrack_process(ASTEROID_FIREWALL_EGRESS,
        &fin, false) == ASTEROID_CONNTRACK_ALLOW);
}

int main(void) {
    test_udp_reverse_and_expiry();
    test_tcp_handshake_and_teardown();
    test_tcp_handshake_reset_cleanup();
    test_tcp_rejects_data_after_fin();
    test_untracked_tcp_and_invalid_metadata();
    test_fixed_capacity_fails_closed();
    puts("ASTEROID stateful connection tracking tests: PASS");
    return 0;
}
