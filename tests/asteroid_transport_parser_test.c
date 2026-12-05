#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <asteroid/icmp.h>
#include <asteroid/udp.h>

static uint16_t read_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint16_t checksum(const uint8_t *p, uint32_t n) {
    uint32_t sum = 0U;
    uint32_t i = 0U;
    for (; i + 1U < n; i += 2U) {
        sum += ((uint32_t)p[i] << 8) | p[i + 1U];
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }
    if (i < n) sum += (uint32_t)p[i] << 8;
    sum = (sum & 0xFFFFU) + (sum >> 16);
    sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)~sum;
}

static uint16_t udp_checksum(const uint8_t *udp, uint16_t length,
                             const asteroid_ipv4_packet_t *ip) {
    uint32_t sum = 0U;
    const uint8_t *parts[3] = {ip->source, ip->destination, udp};
    const uint32_t sizes[3] = {4U,4U,length};
    for (uint32_t p = 0; p < 3U; ++p) {
        uint32_t i = 0U;
        for (; i + 1U < sizes[p]; i += 2U) {
            sum += ((uint32_t)parts[p][i] << 8) | parts[p][i+1U];
            sum = (sum & 0xFFFFU) + (sum >> 16);
        }
        if (i < sizes[p]) sum += (uint32_t)parts[p][i] << 8;
    }
    sum += 17U + length;
    sum = (sum & 0xFFFFU) + (sum >> 16);
    sum = (sum & 0xFFFFU) + (sum >> 16);
    uint16_t result = (uint16_t)~sum;
    return result == 0U ? 0xFFFFU : result;
}

static void test_udp(void) {
    asteroid_ipv4_packet_t ip = {.total_length=32U,.protocol=17U,
        .source={192U,168U,1U,2U},.destination={192U,168U,1U,1U}};
    uint8_t udp[12] = {0x12U,0x34U,0x00U,0x35U,0x00U,0x0CU,0U,0U,
                       0xAAU,0xBBU,0xCCU,0xDDU};
    asteroid_udp_packet_t parsed;
    uint16_t sum = udp_checksum(udp, 12U, &ip);
    udp[6] = (uint8_t)(sum >> 8); udp[7] = (uint8_t)sum;
    assert(asteroid_udp_parse(udp, sizeof(udp), &ip, &parsed));
    assert(parsed.source_port == 0x1234U &&
           parsed.destination_port == 53U && parsed.length == 12U);
    assert(!asteroid_udp_parse(udp, 11U, &ip, &parsed));
    udp[7] ^= 0x01U;
    assert(!asteroid_udp_parse(udp, sizeof(udp), &ip, &parsed));
    udp[6] = 0U; udp[7] = 0U;
    assert(asteroid_udp_parse(udp, sizeof(udp), &ip, &parsed));
    udp[5] = 7U;
    assert(!asteroid_udp_parse(udp, sizeof(udp), &ip, &parsed));
}

static void test_icmp(void) {
    asteroid_ipv4_packet_t ip = {.total_length=32U,.protocol=1U};
    uint8_t icmp[12] = {8U,0U,0U,0U,0x12U,0x34U,0U,1U,
                        0xAAU,0xBBU,0xCCU,0xDDU};
    asteroid_icmp_echo_t parsed;
    uint16_t sum = checksum(icmp, sizeof(icmp));
    icmp[2] = (uint8_t)(sum >> 8); icmp[3] = (uint8_t)sum;
    assert(asteroid_icmp_parse_echo(icmp, sizeof(icmp), &ip, &parsed));
    assert(parsed.type == 8U && parsed.identifier == 0x1234U &&
           parsed.sequence == 1U && parsed.payload_length == 4U);
    assert(!asteroid_icmp_parse_echo(icmp, 7U, &ip, &parsed));
    icmp[0] = 3U;
    assert(!asteroid_icmp_parse_echo(icmp, sizeof(icmp), &ip, &parsed));
    icmp[0] = 8U; icmp[1] = 1U;
    assert(!asteroid_icmp_parse_echo(icmp, sizeof(icmp), &ip, &parsed));
}

int main(void) {
    test_udp();
    test_icmp();
    puts("ASTEROID UDP and ICMP parser tests: PASS");
    return 0;
}
