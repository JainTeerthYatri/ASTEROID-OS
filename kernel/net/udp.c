#include <asteroid/udp.h>

static uint16_t read_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint32_t checksum_add_bytes(uint32_t sum, const uint8_t *data,
                                   uint32_t length) {
    uint32_t i = 0U;
    for (; i + 1U < length; i += 2U) {
        sum += ((uint32_t)data[i] << 8) | data[i + 1U];
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }
    if (i < length) {
        sum += (uint32_t)data[i] << 8;
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }
    return sum;
}

static bool udp_checksum_valid(const uint8_t *payload, uint16_t length,
                               const asteroid_ipv4_packet_t *ipv4) {
    uint32_t sum = 0U;
    sum = checksum_add_bytes(sum, ipv4->source, 4U);
    sum = checksum_add_bytes(sum, ipv4->destination, 4U);
    sum += 17U;
    sum += length;
    sum = checksum_add_bytes(sum, payload, length);
    sum = (sum & 0xFFFFU) + (sum >> 16);
    sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)sum == 0xFFFFU;
}

bool asteroid_udp_parse(const uint8_t *payload, uint32_t length,
                        const asteroid_ipv4_packet_t *ipv4,
                        asteroid_udp_packet_t *packet) {
    if (payload == 0 || ipv4 == 0 || packet == 0 ||
        ipv4->protocol != 17U || ipv4->total_length < 28U ||
        length != (uint32_t)ipv4->total_length - 20U || length < 8U)
        return false;

    uint16_t udp_length = read_be16(payload + 4U);
    uint16_t udp_checksum = read_be16(payload + 6U);
    if (udp_length < 8U || udp_length != length ||
        (udp_checksum != 0U &&
         !udp_checksum_valid(payload, udp_length, ipv4))) return false;

    packet->source_port = read_be16(payload);
    packet->destination_port = read_be16(payload + 2U);
    packet->length = udp_length;
    packet->checksum = udp_checksum;
    return true;
}
