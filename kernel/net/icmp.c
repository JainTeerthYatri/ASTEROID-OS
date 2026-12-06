#include <asteroid/icmp.h>

static uint16_t read_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static bool checksum_valid(const uint8_t *payload, uint32_t length) {
    uint32_t sum = 0U;
    uint32_t i = 0U;
    for (; i + 1U < length; i += 2U) {
        sum += ((uint32_t)payload[i] << 8) | payload[i + 1U];
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }
    if (i < length) sum += (uint32_t)payload[i] << 8;
    sum = (sum & 0xFFFFU) + (sum >> 16);
    sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)sum == 0xFFFFU;
}

bool asteroid_icmp_parse_echo(const uint8_t *payload, uint32_t length,
                              const asteroid_ipv4_packet_t *ipv4,
                              asteroid_icmp_echo_t *packet) {
    if (payload == 0 || ipv4 == 0 || packet == 0 ||
        ipv4->protocol != 1U || ipv4->total_length < 28U ||
        length != (uint32_t)ipv4->total_length - 20U || length < 8U ||
        !checksum_valid(payload, length)) return false;

    if (!((payload[0] == 8U || payload[0] == 0U) && payload[1] == 0U))
        return false;

    packet->type = payload[0];
    packet->code = payload[1];
    packet->identifier = read_be16(payload + 4U);
    packet->sequence = read_be16(payload + 6U);
    packet->payload_length = length - 8U;
    return true;
}
