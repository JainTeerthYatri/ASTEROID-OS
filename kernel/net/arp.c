#include <asteroid/arp.h>

static uint16_t read_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static bool valid_unicast_mac(const uint8_t mac[6]) {
    uint8_t any = 0U;
    for (uint32_t i = 0; i < 6U; ++i) any |= mac[i];
    return any != 0U && (mac[0] & 1U) == 0U;
}

static bool copy_and_match_mac(uint8_t out[6], const uint8_t in[6],
                               const uint8_t expected[6]) {
    uint8_t difference = 0U;
    for (uint32_t i = 0; i < 6U; ++i) {
        out[i] = in[i];
        difference |= (uint8_t)(in[i] ^ expected[i]);
    }
    return difference == 0U;
}

bool asteroid_arp_parse(const uint8_t *payload, uint32_t length,
                        const uint8_t ethernet_source[6],
                        asteroid_arp_packet_t *packet) {
    if (payload == 0 || ethernet_source == 0 || packet == 0 ||
        length < 28U || !valid_unicast_mac(ethernet_source)) return false;
    if (read_be16(payload) != 1U || read_be16(payload + 2U) != 0x0800U ||
        payload[4] != 6U || payload[5] != 4U) return false;

    uint16_t operation = read_be16(payload + 6U);
    if (operation != 1U && operation != 2U) return false;

    if (!copy_and_match_mac(packet->sender_hardware, payload + 8U,
                            ethernet_source)) return false;
    for (uint32_t i = 0; i < 4U; ++i) {
        packet->sender_protocol[i] = payload[14U + i];
        packet->target_protocol[i] = payload[24U + i];
    }
    for (uint32_t i = 0; i < 6U; ++i)
        packet->target_hardware[i] = payload[18U + i];

    /* ARP probes may use 0.0.0.0 as sender IP and zero target MAC in a
       request. Replies must name a unicast target hardware address. */
    if (operation == 2U && !valid_unicast_mac(packet->target_hardware))
        return false;

    packet->operation = operation;
    return true;
}
