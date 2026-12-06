#ifndef ASTEROID_TCP_STACK_H
#define ASTEROID_TCP_STACK_H

#include <stdbool.h>
#include <stdint.h>
#include <asteroid/ipv4.h>
#include <asteroid/tcp.h>

#define ASTEROID_TCP_LISTENER_MAX 8U
#define ASTEROID_TCP_CONNECTION_MAX 16U
#define ASTEROID_TCP_BUFFER_MAX 512U
#define ASTEROID_TCP_RETRANSMIT_MAX 3U

/* Initial bounded passive-server profile: fixed 512-byte buffers, one
   outstanding segment per connection, validates and ignores peer TCP options; active connect supported. */
void asteroid_tcp_stack_init(void);
bool asteroid_tcp_listen_process(uint32_t pid, uint16_t port);
/* Active connect is same-subnet only. Returns -11 after ARP discovery is sent;
   retry after the neighbor reply has been processed. */
int32_t asteroid_tcp_connect_process(uint32_t pid, uint16_t local_port,
                                     uint32_t remote_ipv4, uint16_t remote_port,
                                     uint32_t *socket_id);
bool asteroid_tcp_unlisten_process(uint32_t pid, uint16_t port);
int32_t asteroid_tcp_accept_process(uint32_t pid, uint16_t port,
                                    uint32_t *socket_id);
/* Readiness bits: CONNECTED=1, READABLE=2, WRITABLE=4, CLOSING=8. */
int32_t asteroid_tcp_status_process(uint32_t pid, uint32_t socket_id);
int32_t asteroid_tcp_send_process(uint32_t pid, uint32_t socket_id,
                                  const uint8_t *payload, uint32_t length);
int32_t asteroid_tcp_receive_process(uint32_t pid, uint32_t socket_id,
                                     uint8_t *buffer, uint32_t capacity);
int32_t asteroid_tcp_close_process_socket(uint32_t pid, uint32_t socket_id);
void asteroid_tcp_close_process(uint32_t pid);

/* Called only after IPv4/TCP parsing and ingress firewall approval. */
void asteroid_tcp_stack_input(const asteroid_ipv4_packet_t *ip,
                              const uint8_t source_mac[6],
                              const asteroid_tcp_packet_t *tcp,
                              const uint8_t *payload);
void asteroid_tcp_stack_tick(void);
typedef struct {
    uint32_t inbound_test_packets;
    uint32_t tuple_misses;
    uint32_t remote_mac_mismatches;
    uint32_t synack_packets;
    uint32_t synack_ack_mismatches;
    uint32_t ack_send_failures;
    uint32_t rst_packets;
    uint32_t last_remote_ip;
    uint16_t last_remote_port;
    uint16_t last_local_port;
    uint16_t last_flags;
    uint32_t last_acknowledgement;
    uint32_t expected_acknowledgement;
} asteroid_tcp_debug_stats_t;

void asteroid_tcp_stack_get_debug_stats(asteroid_tcp_debug_stats_t *stats);
uint32_t asteroid_tcp_connection_count(void);

#endif
