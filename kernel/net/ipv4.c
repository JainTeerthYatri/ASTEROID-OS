#include <asteroid/ipv4.h>

static uint16_t read_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static bool checksum_valid(const uint8_t *header, uint32_t length) {
    uint32_t sum = 0U;
    for (uint32_t i = 0; i < length; i += 2U) {
        sum += ((uint32_t)header[i] << 8) | header[i + 1U];
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }
    sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)sum == 0xFFFFU;
}

bool asteroid_ipv4_parse(const uint8_t *payload, uint32_t length,
                         asteroid_ipv4_packet_t *packet) {
    if (payload == 0 || packet == 0 || length < 20U) return false;
    if ((payload[0] >> 4) != 4U || (payload[0] & 0x0FU) != 5U)
        return false;

    uint16_t total_length = read_be16(payload + 2U);
    uint16_t fragment = read_be16(payload + 6U);
    if (total_length < 20U || total_length > length || payload[8] == 0U ||
        (fragment & 0xBFFFU) != 0U ||
        !checksum_valid(payload, 20U)) return false;

    packet->total_length = total_length;
    packet->identification = read_be16(payload + 4U);
    packet->ttl = payload[8];
    packet->protocol = payload[9];
    for (uint32_t i = 0; i < 4U; ++i) {
        packet->source[i] = payload[12U + i];
        packet->destination[i] = payload[16U + i];
    }
    return true;
}
