#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <asteroid/tcp.h>

static uint16_t checksum(const uint8_t *p, uint32_t n,
                         const asteroid_ipv4_packet_t *ip) {
    uint32_t sum = 0U;
    const uint8_t *parts[3] = {ip->source, ip->destination, p};
    const uint32_t sizes[3] = {4U,4U,n};
    for (uint32_t k = 0; k < 3U; ++k) {
        uint32_t i = 0U;
        for (; i + 1U < sizes[k]; i += 2U) {
            sum += ((uint32_t)parts[k][i] << 8) | parts[k][i+1U];
            sum = (sum & 0xFFFFU) + (sum >> 16);
        }
        if (i < sizes[k]) sum += (uint32_t)parts[k][i] << 8;
    }
    sum += 6U + n;
    sum = (sum & 0xFFFFU) + (sum >> 16);
    sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)~sum;
}

static void make_tcp(uint8_t tcp[20], const asteroid_ipv4_packet_t *ip) {
    for (uint32_t i = 0; i < 20U; ++i) tcp[i] = 0U;
    tcp[0] = 0x30U; tcp[1] = 0x39U;
    tcp[2] = 0x00U; tcp[3] = 0x50U;
    tcp[4] = 0x01U; tcp[7] = 0x02U;
    tcp[12] = 0x50U;
    tcp[13] = ASTEROID_TCP_FLAG_SYN;
    tcp[14] = 0x20U; tcp[15] = 0x00U;
    uint16_t sum = checksum(tcp, 20U, ip);
    tcp[16] = (uint8_t)(sum >> 8); tcp[17] = (uint8_t)sum;
}

int main(void) {
    asteroid_ipv4_packet_t ip = {.total_length=40U,.protocol=6U,
        .source={10U,0U,0U,1U},.destination={10U,0U,0U,2U}};
    asteroid_tcp_packet_t parsed;
    uint8_t tcp[24] = {0};
    make_tcp(tcp, &ip);
    assert(asteroid_tcp_parse(tcp, 20U, &ip, &parsed));
    assert(parsed.source_port == 12345U && parsed.destination_port == 80U);
    assert(parsed.flags == ASTEROID_TCP_FLAG_SYN && parsed.header_length == 20U);
    assert(!asteroid_tcp_parse(tcp, 19U, &ip, &parsed));

    tcp[12] = 0x40U;
    assert(!asteroid_tcp_parse(tcp, 20U, &ip, &parsed));
    make_tcp(tcp, &ip);
    tcp[13] = ASTEROID_TCP_FLAG_SYN | ASTEROID_TCP_FLAG_FIN;
    tcp[16] = 0U; tcp[17] = 0U;
    uint16_t sum = checksum(tcp, 20U, &ip);
    tcp[16] = (uint8_t)(sum >> 8); tcp[17] = (uint8_t)sum;
    assert(!asteroid_tcp_parse(tcp, 20U, &ip, &parsed));

    make_tcp(tcp, &ip);
    tcp[12] = 0x60U;
    tcp[20] = 2U; tcp[21] = 1U; /* malformed MSS option length */
    tcp[22] = 0U; tcp[23] = 0U;
    ip.total_length = 44U;
    sum = checksum(tcp, 24U, &ip);
    tcp[16] = (uint8_t)(sum >> 8); tcp[17] = (uint8_t)sum;
    assert(!asteroid_tcp_parse(tcp, 24U, &ip, &parsed));

    puts("ASTEROID TCP parser tests: PASS");
    return 0;
}
