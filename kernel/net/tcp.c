#include <asteroid/tcp.h>

static uint16_t read_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint32_t read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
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

static bool checksum_valid(const uint8_t *payload, uint16_t length,
                           const asteroid_ipv4_packet_t *ipv4) {
    uint32_t sum = 0U;
    sum = checksum_add_bytes(sum, ipv4->source, 4U);
    sum = checksum_add_bytes(sum, ipv4->destination, 4U);
    sum += 6U;
    sum += length;
    sum = checksum_add_bytes(sum, payload, length);
    sum = (sum & 0xFFFFU) + (sum >> 16);
    sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)sum == 0xFFFFU;
}

static bool options_valid(const uint8_t *options, uint32_t length) {
    uint32_t offset = 0U;
    while (offset < length) {
        uint8_t kind = options[offset];
        if (kind == 0U) {
            for (uint32_t i = offset + 1U; i < length; ++i)
                if (options[i] != 0U) return false;
            return true;
        }
        if (kind == 1U) {
            ++offset;
            continue;
        }
        if (length - offset < 2U) return false;
        uint8_t option_length = options[offset + 1U];
        if (option_length < 2U || option_length > length - offset)
            return false;
        if ((kind == 2U && option_length != 4U) ||
            (kind == 3U && option_length != 3U) ||
            (kind == 4U && option_length != 2U) ||
            (kind == 8U && option_length != 10U) ||
            (kind == 5U && (option_length < 10U ||
                            ((option_length - 2U) % 8U) != 0U)))
            return false;
        offset += option_length;
    }
    return true;
}

bool asteroid_tcp_parse(const uint8_t *payload, uint32_t length,
                        const asteroid_ipv4_packet_t *ipv4,
                        asteroid_tcp_packet_t *packet) {
    if (payload == 0 || ipv4 == 0 || packet == 0 ||
        ipv4->protocol != 6U || ipv4->total_length < 40U ||
        length != (uint32_t)ipv4->total_length - 20U || length < 20U)
        return false;

    uint32_t header_length = (uint32_t)(payload[12] >> 4) * 4U;
    if (header_length < 20U || header_length > length ||
        (payload[12] & 0x0EU) != 0U) return false;
    if (header_length > 20U &&
        !options_valid(payload + 20U, header_length - 20U)) return false;

    uint16_t flags = (uint16_t)(((uint16_t)(payload[12] & 1U) << 8) |
                                payload[13]);
    if (((flags & ASTEROID_TCP_FLAG_SYN) != 0U &&
         (flags & (ASTEROID_TCP_FLAG_FIN | ASTEROID_TCP_FLAG_RST)) != 0U) ||
        ((flags & ASTEROID_TCP_FLAG_FIN) != 0U &&
         (flags & ASTEROID_TCP_FLAG_RST) != 0U) ||
        !checksum_valid(payload, (uint16_t)length, ipv4)) return false;

    packet->source_port = read_be16(payload);
    packet->destination_port = read_be16(payload + 2U);
    packet->sequence = read_be32(payload + 4U);
    packet->acknowledgement = read_be32(payload + 8U);
    packet->flags = flags;
    packet->window = read_be16(payload + 14U);
    packet->checksum = read_be16(payload + 16U);
    packet->urgent_pointer = read_be16(payload + 18U);
    packet->header_length = (uint16_t)header_length;
    packet->payload_length = length - header_length;
    return true;
}
