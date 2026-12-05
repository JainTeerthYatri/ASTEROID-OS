#ifndef ASTEROID_TCP_H
#define ASTEROID_TCP_H

#include <stdbool.h>
#include <stdint.h>
#include <asteroid/ipv4.h>

#define ASTEROID_TCP_FLAG_FIN 0x001U
#define ASTEROID_TCP_FLAG_SYN 0x002U
#define ASTEROID_TCP_FLAG_RST 0x004U
#define ASTEROID_TCP_FLAG_PSH 0x008U
#define ASTEROID_TCP_FLAG_ACK 0x010U
#define ASTEROID_TCP_FLAG_URG 0x020U
#define ASTEROID_TCP_FLAG_ECE 0x040U
#define ASTEROID_TCP_FLAG_CWR 0x080U
#define ASTEROID_TCP_FLAG_NS  0x100U

typedef struct {
    uint16_t source_port;
    uint16_t destination_port;
    uint32_t sequence;
    uint32_t acknowledgement;
    uint16_t flags;
    uint16_t window;
    uint16_t checksum;
    uint16_t urgent_pointer;
    uint16_t header_length;
    uint32_t payload_length;
} asteroid_tcp_packet_t;

/* Validates TCP header/options bounds, flag combinations, and IPv4 pseudo
   header checksum. This is a parser only, not a TCP connection state machine. */
bool asteroid_tcp_parse(const uint8_t *payload, uint32_t length,
                        const asteroid_ipv4_packet_t *ipv4,
                        asteroid_tcp_packet_t *packet);

#endif
