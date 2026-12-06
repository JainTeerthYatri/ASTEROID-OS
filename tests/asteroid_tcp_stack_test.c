#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#define ASTEROID_RANDOM_TESTING 1
#include <asteroid/net.h>
#include <asteroid/random.h>
#include <asteroid/tcp_stack.h>

static const uint8_t local_ip[4] = {10U,0U,2U,15U};
static const uint8_t remote_mac[6] = {0x02U,0x11U,0x22U,0x33U,0x44U,0x55U};
static uint64_t now_ticks = 100U;
static uint8_t transmitted[64][600];
static uint32_t transmitted_length[64];
static uint32_t transmitted_count;
static uint32_t arp_requests;
static uint16_t peer_window = ASTEROID_TCP_BUFFER_MAX;

uint64_t asteroid_timer_ticks(void) { return now_ticks; }

bool asteroid_net_arp_lookup(const uint8_t address[4], uint8_t mac[6]) {
    if (address[0] != 10U || address[1] != 0U ||
        address[2] != 2U || address[3] != 2U) return false;
    for (uint32_t i = 0; i < 6U; ++i) mac[i] = remote_mac[i];
    return true;
}

int32_t asteroid_net_arp_request(uint32_t destination_ipv4) {
    (void)destination_ipv4;
    ++arp_requests;
    return 0;
}

bool asteroid_net_get_ipv4(uint8_t ip[4], uint8_t mask[4]) {
    if (ip == 0 || mask == 0) return false;
    for (uint32_t i = 0; i < 4U; ++i) {
        ip[i] = local_ip[i];
        mask[i] = (uint8_t)(i == 3U ? 0U : 255U);
    }
    return true;
}

int32_t asteroid_net_send_ipv4(const uint8_t destination_mac[6],
                               const uint8_t destination_ip[4],
                               uint8_t protocol, const uint8_t *payload,
                               uint32_t payload_length) {
    (void)destination_mac; (void)destination_ip;
    assert(protocol == 6U && payload != 0 && payload_length <= 600U);
    assert(transmitted_count < 64U);
    for (uint32_t i = 0; i < payload_length; ++i)
        transmitted[transmitted_count][i] = payload[i];
    transmitted_length[transmitted_count] = payload_length;
    ++transmitted_count;
    return 0;
}

static uint32_t read32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

static void make_packet(asteroid_ipv4_packet_t *ip,
                        asteroid_tcp_packet_t *tcp,
                        uint32_t remote_ip, uint16_t remote_port,
                        uint16_t local_port, uint32_t sequence,
                        uint32_t acknowledgement, uint16_t flags,
                        const uint8_t *payload, uint32_t length) {
    *ip = (asteroid_ipv4_packet_t){0};
    ip->source[0] = (uint8_t)(remote_ip >> 24);
    ip->source[1] = (uint8_t)(remote_ip >> 16);
    ip->source[2] = (uint8_t)(remote_ip >> 8);
    ip->source[3] = (uint8_t)remote_ip;
    for (uint32_t i = 0; i < 4U; ++i) ip->destination[i] = local_ip[i];
    ip->protocol = 6U;
    ip->total_length = (uint16_t)(40U + length);
    *tcp = (asteroid_tcp_packet_t){
        .source_port = remote_port,
        .destination_port = local_port,
        .sequence = sequence,
        .acknowledgement = acknowledgement,
        .flags = flags,
        .window = peer_window,
        .header_length = 20U,
        .payload_length = length
    };
    (void)payload;
}

static void input(uint32_t remote_ip, uint16_t remote_port,
                  uint16_t local_port, uint32_t sequence,
                  uint32_t acknowledgement, uint16_t flags,
                  const uint8_t *payload, uint32_t length) {
    asteroid_ipv4_packet_t ip;
    asteroid_tcp_packet_t tcp;
    make_packet(&ip, &tcp, remote_ip, remote_port, local_port,
                sequence, acknowledgement, flags, payload, length);
    asteroid_tcp_stack_input(&ip, remote_mac, &tcp, payload);
}

static void validate_transmitted(uint32_t index, uint8_t flags,
                                 uint32_t sequence, uint32_t acknowledgement) {
    assert(index < transmitted_count);
    assert(transmitted_length[index] >= 20U);
    assert(transmitted[index][13] == flags);
    assert(read32(transmitted[index] + 4U) == sequence);
    assert(read32(transmitted[index] + 8U) == acknowledgement);
    asteroid_ipv4_packet_t ip = {0};
    ip.protocol = 6U;
    ip.total_length = (uint16_t)(20U + transmitted_length[index]);
    for (uint32_t i = 0; i < 4U; ++i) {
        ip.source[i] = local_ip[i];
        ip.destination[i] = (uint8_t)(0x0A000202U >> (24U - i * 8U));
    }
    asteroid_tcp_packet_t parsed;
    assert(asteroid_tcp_parse(transmitted[index], transmitted_length[index],
                              &ip, &parsed));
}

static void test_handshake_data_and_close(void) {
    transmitted_count = 0U;
    peer_window = ASTEROID_TCP_BUFFER_MAX;
    asteroid_tcp_stack_init();
    assert(asteroid_tcp_listen_process(42U, 8080U));
    assert(!asteroid_tcp_listen_process(43U, 8080U));
    assert(!asteroid_tcp_listen_process(42U, 8080U));
    input(0x0A000202U, 40000U, 8080U, 100U, 0U,
          ASTEROID_TCP_FLAG_SYN, 0, 0U);
    assert(transmitted_count == 1U);
    uint32_t server_isn = read32(transmitted[0] + 4U);
    validate_transmitted(0U, ASTEROID_TCP_FLAG_SYN | ASTEROID_TCP_FLAG_ACK,
                         server_isn, 101U);
    input(0x0A000202U, 40000U, 8080U, 101U, server_isn + 1U,
          ASTEROID_TCP_FLAG_ACK, 0, 0U);
    uint32_t socket = 0U;
    assert(asteroid_tcp_accept_process(43U, 8080U, &socket) == -9);
    assert(asteroid_tcp_accept_process(42U, 8080U, &socket) == 0);
    assert(socket != 0U);
    assert(asteroid_tcp_status_process(42U, socket) == 0x05);
    assert(asteroid_tcp_status_process(43U, socket) == -9);
    assert(asteroid_tcp_accept_process(42U, 8080U, &socket) == -11);

    const uint8_t inbound[3] = {'a','b','c'};
    input(0x0A000202U, 40000U, 8080U, 101U, server_isn + 1U,
          ASTEROID_TCP_FLAG_ACK | ASTEROID_TCP_FLAG_PSH, inbound, 3U);
    assert(transmitted_count == 2U);
    validate_transmitted(1U, ASTEROID_TCP_FLAG_ACK,
                         server_isn + 1U, 104U);
    assert(asteroid_tcp_status_process(42U, socket) == 0x07);
    uint8_t receive_buffer[8] = {0};
    assert(asteroid_tcp_receive_process(43U, socket, receive_buffer, 8U) == -9);
    assert(asteroid_tcp_receive_process(42U, socket, receive_buffer, 8U) == 3);
    assert(receive_buffer[0] == 'a' && receive_buffer[1] == 'b' &&
           receive_buffer[2] == 'c');
    assert(transmitted_count == 3U); /* receive-window update ACK */
    assert(asteroid_tcp_status_process(42U, socket) == 0x05);
    validate_transmitted(2U, ASTEROID_TCP_FLAG_ACK, server_isn + 1U, 104U);
    assert(asteroid_tcp_receive_process(42U, socket, receive_buffer, 8U) == -11);

    const uint8_t outbound[3] = {'x','y','z'};
    assert(asteroid_tcp_send_process(42U, socket, outbound, 3U) == 3);
    assert(transmitted_count == 4U);
    validate_transmitted(3U, ASTEROID_TCP_FLAG_ACK | ASTEROID_TCP_FLAG_PSH,
                         server_isn + 1U, 104U);
    assert(asteroid_tcp_send_process(42U, socket, outbound, 3U) == -11);
    input(0x0A000202U, 40000U, 8080U, 104U, server_isn + 4U,
          ASTEROID_TCP_FLAG_ACK, 0, 0U);

    input(0x0A000202U, 40000U, 8080U, 200U, server_isn + 4U,
          ASTEROID_TCP_FLAG_ACK | ASTEROID_TCP_FLAG_PSH, inbound, 3U);
    assert(transmitted_count == 5U);
    validate_transmitted(4U, ASTEROID_TCP_FLAG_ACK,
                         server_isn + 4U, 104U);
    assert(asteroid_tcp_receive_process(42U, socket, receive_buffer, 8U) == -11);

    assert(asteroid_tcp_close_process_socket(42U, socket) == 0);
    assert(asteroid_tcp_status_process(42U, socket) == 0x09);
    assert(transmitted_count == 6U);
    validate_transmitted(5U, ASTEROID_TCP_FLAG_FIN | ASTEROID_TCP_FLAG_ACK,
                         server_isn + 4U, 104U);
    input(0x0A000202U, 40000U, 8080U, 104U, server_isn + 5U,
          ASTEROID_TCP_FLAG_ACK, 0, 0U);
    input(0x0A000202U, 40000U, 8080U, 104U, server_isn + 5U,
          ASTEROID_TCP_FLAG_FIN | ASTEROID_TCP_FLAG_ACK, 0, 0U);
    assert(transmitted_count == 7U);
    validate_transmitted(6U, ASTEROID_TCP_FLAG_ACK,
                         server_isn + 5U, 105U);
    now_ticks += 6000U;
    asteroid_tcp_stack_tick();
    assert(asteroid_tcp_connection_count() == 0U);
    assert(asteroid_tcp_close_process_socket(42U, socket) == -9);
}

static void test_retransmission_and_exhaustion(void) {
    asteroid_tcp_stack_init();
    transmitted_count = 0U;
    assert(asteroid_tcp_listen_process(42U, 8080U));
    input(0x0A000202U, 40001U, 8080U, 200U, 0U,
          ASTEROID_TCP_FLAG_SYN, 0, 0U);
    assert(transmitted_count == 1U);
    now_ticks += 100U;
    asteroid_tcp_stack_tick();
    assert(transmitted_count == 2U);
    now_ticks += 200U;
    asteroid_tcp_stack_tick();
    assert(transmitted_count == 3U);
    now_ticks += 400U;
    asteroid_tcp_stack_tick();
    assert(transmitted_count == 4U);
    now_ticks += 800U;
    asteroid_tcp_stack_tick();
    assert(asteroid_tcp_connection_count() == 0U);
    uint32_t socket = 0U;
    assert(asteroid_tcp_accept_process(42U, 8080U, &socket) == -11);
}

static void test_active_connect(void) {
    asteroid_tcp_stack_init();
    transmitted_count = 0U;
    arp_requests = 0U;
    uint32_t socket = 0U;
    assert(asteroid_tcp_connect_process(42U, 50001U, 0x0A000302U,
        80U, &socket) == -101);
    assert(arp_requests == 0U && socket == 0U);
    assert(asteroid_tcp_connect_process(42U, 50000U, 0x0A000203U,
        80U, &socket) == -11);
    assert(arp_requests == 1U && socket == 0U);
    assert(asteroid_tcp_connect_process(42U, 50000U, 0x0A000202U,
        80U, &socket) == 0);
    assert(socket != 0U && transmitted_count == 1U);
    assert(asteroid_tcp_connect_process(42U, 50000U, 0x0A000202U,
        81U, &socket) == -98);
    assert(asteroid_tcp_send_process(42U, socket, (const uint8_t *)"x", 1U) == -107);
    uint32_t client_isn = read32(transmitted[0] + 4U);
    validate_transmitted(0U, ASTEROID_TCP_FLAG_SYN, client_isn, 0U);

    input(0x0A000202U, 80U, 50000U, 900U, client_isn + 1U,
          ASTEROID_TCP_FLAG_SYN | ASTEROID_TCP_FLAG_ACK, 0, 0U);
    assert(transmitted_count == 2U);
    validate_transmitted(1U, ASTEROID_TCP_FLAG_ACK,
                         client_isn + 1U, 901U);

    const uint8_t incoming[2] = {'o','k'};
    input(0x0A000202U, 80U, 50000U, 901U, client_isn + 1U,
          ASTEROID_TCP_FLAG_ACK | ASTEROID_TCP_FLAG_PSH, incoming, 2U);
    assert(transmitted_count == 3U);
    validate_transmitted(2U, ASTEROID_TCP_FLAG_ACK,
                         client_isn + 1U, 903U);
    uint8_t buffer[8] = {0};
    assert(asteroid_tcp_receive_process(42U, socket, buffer, sizeof(buffer)) == 2);
    assert(buffer[0] == 'o' && buffer[1] == 'k');

    const uint8_t outgoing[2] = {'h','i'};
    assert(asteroid_tcp_send_process(42U, socket, outgoing, 2U) == 2);
    assert(transmitted_count == 5U);
    validate_transmitted(4U, ASTEROID_TCP_FLAG_ACK | ASTEROID_TCP_FLAG_PSH,
                         client_isn + 1U, 903U);
    input(0x0A000202U, 80U, 50000U, 903U, client_isn + 3U,
          ASTEROID_TCP_FLAG_ACK, 0, 0U);
    assert(asteroid_tcp_close_process_socket(42U, socket) == 0);
    assert(asteroid_tcp_connection_count() == 1U);
    asteroid_tcp_close_process(42U);
    assert(asteroid_tcp_connection_count() == 0U);
    assert(asteroid_tcp_send_process(42U, socket, outgoing, 2U) == -9);
}

static void test_connection_capacity_and_rst(void) {
    asteroid_tcp_stack_init();
    transmitted_count = 0U;
    assert(asteroid_tcp_listen_process(42U, 8080U));
    for (uint32_t i = 0; i < ASTEROID_TCP_CONNECTION_MAX; ++i) {
        uint32_t ip = 0x0A000200U + i + 1U;
        input(ip, (uint16_t)(41000U + i), 8080U, 1000U + i, 0U,
              ASTEROID_TCP_FLAG_SYN, 0, 0U);
    }
    assert(asteroid_tcp_connection_count() == ASTEROID_TCP_CONNECTION_MAX);
    uint32_t before = transmitted_count;
    input(0x0A0002F0U, 42000U, 8080U, 99U, 0U,
          ASTEROID_TCP_FLAG_SYN, 0, 0U);
    assert(transmitted_count == before);

    asteroid_tcp_stack_init();
    transmitted_count = 0U;
    assert(asteroid_tcp_listen_process(42U, 8080U));
    input(0x0A000202U, 43000U, 8080U, 500U, 0U,
          ASTEROID_TCP_FLAG_SYN, 0, 0U);
    uint32_t isn = read32(transmitted[0] + 4U);
    input(0x0A000202U, 43000U, 8080U, 501U, isn + 1U,
          ASTEROID_TCP_FLAG_ACK, 0, 0U);
    uint32_t socket = 0U;
    assert(asteroid_tcp_accept_process(42U, 8080U, &socket) == 0);
    input(0x0A000202U, 43000U, 8080U, 501U, isn + 1U,
          ASTEROID_TCP_FLAG_RST, 0, 0U);
    assert(asteroid_tcp_connection_count() == 0U);
    assert(asteroid_tcp_status_process(42U, socket) == -9);
    assert(asteroid_tcp_send_process(42U, socket, (const uint8_t *)"x", 1U) == -9);

    asteroid_tcp_stack_init();
    assert(asteroid_tcp_listen_process(42U, 8080U));
    assert(asteroid_tcp_listen_process(42U, 8081U));
    assert(asteroid_tcp_listen_process(42U, 8082U));
    assert(asteroid_tcp_listen_process(42U, 8083U));
    assert(asteroid_tcp_listen_process(42U, 8084U));
    assert(asteroid_tcp_listen_process(42U, 8085U));
    assert(asteroid_tcp_listen_process(42U, 8086U));
    assert(asteroid_tcp_listen_process(42U, 8087U));
    assert(!asteroid_tcp_listen_process(42U, 8088U));
    asteroid_tcp_close_process(42U);
    assert(asteroid_tcp_listen_process(43U, 8080U));
    asteroid_tcp_close_process(43U);
}

static void test_peer_window_and_data_on_final_ack(void) {
    asteroid_tcp_stack_init();
    transmitted_count = 0U;
    peer_window = ASTEROID_TCP_BUFFER_MAX;
    assert(asteroid_tcp_listen_process(42U, 8082U));
    input(0x0A000202U, 40002U, 8082U, 700U, 0U,
          ASTEROID_TCP_FLAG_SYN, 0, 0U);
    uint32_t server_isn = read32(transmitted[0] + 4U);
    const uint8_t first = 'q';
    input(0x0A000202U, 40002U, 8082U, 701U, server_isn + 1U,
          ASTEROID_TCP_FLAG_ACK | ASTEROID_TCP_FLAG_PSH, &first, 1U);
    uint32_t socket = 0U;
    assert(asteroid_tcp_accept_process(42U, 8082U, &socket) == 0);
    uint8_t received[4] = {0};
    assert(asteroid_tcp_receive_process(42U, socket, received, sizeof(received)) == 1);
    assert(received[0] == first);

    asteroid_tcp_stack_init();
    transmitted_count = 0U;
    peer_window = ASTEROID_TCP_BUFFER_MAX;
    uint32_t client_socket = 0U;
    assert(asteroid_tcp_connect_process(42U, 50100U, 0x0A000202U,
        80U, &client_socket) == 0);
    uint32_t client_isn = read32(transmitted[0] + 4U);
    peer_window = 2U;
    input(0x0A000202U, 80U, 50100U, 900U, client_isn + 1U,
          ASTEROID_TCP_FLAG_SYN | ASTEROID_TCP_FLAG_ACK, 0, 0U);
    peer_window = ASTEROID_TCP_BUFFER_MAX;
    const uint8_t payload[4] = {'a','b','c','d'};
    assert(asteroid_tcp_send_process(42U, client_socket, payload, sizeof(payload)) == 2);
    assert(transmitted_count == 3U && transmitted_length[2] == 22U);
    assert(transmitted[2][20] == 'a' && transmitted[2][21] == 'b');
    peer_window = 0U;
    input(0x0A000202U, 80U, 50100U, 901U, client_isn + 3U,
          ASTEROID_TCP_FLAG_ACK, 0, 0U);
    peer_window = ASTEROID_TCP_BUFFER_MAX;
    assert(asteroid_tcp_send_process(42U, client_socket, payload, sizeof(payload)) == -11);
}

int main(void) {
    static const uint64_t seed[4] = {
        0x1020304050607080ULL, 0x1122334455667788ULL,
        0x8877665544332211ULL, 0xA5A5C3C35A5A3C3CULL
    };
    assert(!asteroid_random_init(NULL, 0U));
    assert(!asteroid_tcp_listen_process(42U, 8080U));
    uint32_t unavailable_socket = 0U;
    assert(asteroid_tcp_connect_process(42U, 50000U, 0x0A000202U, 80U,
                                        &unavailable_socket) == -19);
    assert(asteroid_random_init(seed, 4U));
    test_peer_window_and_data_on_final_ack();
    test_handshake_data_and_close();
    test_retransmission_and_exhaustion();
    test_active_connect();
    test_connection_capacity_and_rst();
    puts("ASTEROID bounded TCP stack tests: PASS");
    return 0;
}
