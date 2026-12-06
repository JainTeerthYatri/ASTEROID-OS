#include <asteroid/tcp_stack.h>
#include <asteroid/net.h>
#include <asteroid/random.h>
#include <asteroid/timer.h>

#define TCP_FLAG_FIN ASTEROID_TCP_FLAG_FIN
#define TCP_FLAG_SYN ASTEROID_TCP_FLAG_SYN
#define TCP_FLAG_RST ASTEROID_TCP_FLAG_RST
#define TCP_FLAG_PSH ASTEROID_TCP_FLAG_PSH
#define TCP_FLAG_ACK ASTEROID_TCP_FLAG_ACK
#define TCP_RTO_TICKS 100ULL
#define TCP_IDLE_TIMEOUT_TICKS 720000ULL
#define TCP_TIME_WAIT_TICKS 6000ULL

typedef enum {
    TCP_STATE_FREE = 0,
    TCP_STATE_SYN_SENT,
    TCP_STATE_SYN_RECEIVED,
    TCP_STATE_ESTABLISHED,
    TCP_STATE_CLOSE_WAIT,
    TCP_STATE_FIN_WAIT_1,
    TCP_STATE_FIN_WAIT_2,
    TCP_STATE_LAST_ACK,
    TCP_STATE_TIME_WAIT
} tcp_state_t;

typedef struct {
    bool active;
    uint32_t owner_pid;
    uint16_t port;
} tcp_listener_t;

typedef struct {
    bool active;
    bool accepted;
    bool pending;
    uint32_t generation;
    uint32_t socket_id;
    uint32_t owner_pid;
    uint16_t listener_port;
    uint16_t local_port;
    uint16_t remote_port;
    uint32_t local_ip;
    uint32_t remote_ip;
    uint8_t remote_mac[6];
    tcp_state_t state;
    uint32_t snd_una;
    uint32_t snd_nxt;
    uint32_t rcv_nxt;
    uint16_t remote_window;
    uint64_t last_activity;
    uint64_t retransmit_deadline;
    uint64_t time_wait_deadline;
    uint8_t retries;
    uint16_t pending_flags;
    uint16_t pending_length;
    uint32_t pending_sequence;
    uint32_t pending_acknowledgement;
    uint8_t pending_payload[ASTEROID_TCP_BUFFER_MAX];
    uint16_t receive_length;
    uint8_t receive_buffer[ASTEROID_TCP_BUFFER_MAX];
} tcp_connection_t;

static tcp_listener_t listeners[ASTEROID_TCP_LISTENER_MAX];
static tcp_connection_t connections[ASTEROID_TCP_CONNECTION_MAX];
static uint32_t generations[ASTEROID_TCP_CONNECTION_MAX];
static asteroid_tcp_debug_stats_t debug_stats;

static void write_be16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void write_be32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)(value >> 24);
    p[1] = (uint8_t)(value >> 16);
    p[2] = (uint8_t)(value >> 8);
    p[3] = (uint8_t)value;
}

static uint32_t address_to_u32(const uint8_t ip[4]) {
    return ((uint32_t)ip[0] << 24) | ((uint32_t)ip[1] << 16) |
           ((uint32_t)ip[2] << 8) | ip[3];
}

static void u32_to_address(uint32_t value, uint8_t ip[4]) {
    ip[0] = (uint8_t)(value >> 24);
    ip[1] = (uint8_t)(value >> 16);
    ip[2] = (uint8_t)(value >> 8);
    ip[3] = (uint8_t)value;
}

static uint32_t checksum_add(uint32_t sum, const uint8_t *data,
                             uint32_t length) {
    uint32_t i = 0U;
    for (; i + 1U < length; i += 2U) {
        sum += ((uint32_t)data[i] << 8) | data[i + 1U];
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }
    if (i < length) sum += (uint32_t)data[i] << 8;
    return sum;
}

static uint16_t tcp_checksum(const uint8_t source[4],
                             const uint8_t destination[4],
                             const uint8_t *segment, uint16_t length) {
    uint32_t sum = 0U;
    sum = checksum_add(sum, source, 4U);
    sum = checksum_add(sum, destination, 4U);
    sum += 6U + length;
    sum = checksum_add(sum, segment, length);
    sum = (sum & 0xFFFFU) + (sum >> 16);
    sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)~sum;
}

static bool send_segment(tcp_connection_t *connection, uint32_t sequence,
                         uint32_t acknowledgement, uint16_t flags,
                         const uint8_t *payload, uint16_t payload_length) {
    if (connection == 0 || payload_length > ASTEROID_TCP_BUFFER_MAX ||
        (payload_length != 0U && payload == 0)) return false;
    uint16_t length = (uint16_t)(20U + payload_length);
    uint8_t segment[20U + ASTEROID_TCP_BUFFER_MAX] = {0};
    write_be16(segment, connection->local_port);
    write_be16(segment + 2U, connection->remote_port);
    write_be32(segment + 4U, sequence);
    write_be32(segment + 8U, acknowledgement);
    segment[12] = 0x50U;
    segment[13] = (uint8_t)flags;
    uint16_t receive_window = (uint16_t)(ASTEROID_TCP_BUFFER_MAX - connection->receive_length);
    write_be16(segment + 14U, receive_window);
    for (uint32_t i = 0; i < payload_length; ++i)
        segment[20U + i] = payload[i];
    uint8_t source[4], destination[4];
    u32_to_address(connection->local_ip, source);
    u32_to_address(connection->remote_ip, destination);
    write_be16(segment + 16U, tcp_checksum(source, destination,
                                            segment, length));
    return asteroid_net_send_ipv4(connection->remote_mac, destination,
                                   6U, segment, length) == 0;
}

static bool send_ack(tcp_connection_t *connection) {
    return send_segment(connection, connection->snd_nxt,
                        connection->rcv_nxt, TCP_FLAG_ACK, 0, 0U);
}

static void clear_connection(uint32_t index) {
    uint32_t generation = generations[index] + 1U;
    if (generation == 0U || generation > 0x00FFFFFFU) generation = 1U;
    generations[index] = generation;
    connections[index] = (tcp_connection_t){0};
}

static tcp_connection_t *allocate_connection(uint32_t *index_out) {
    for (uint32_t i = 0; i < ASTEROID_TCP_CONNECTION_MAX; ++i) {
        if (!connections[i].active) {
            *index_out = i;
            return &connections[i];
        }
    }
    return 0;
}

static uint32_t make_socket_id(uint32_t index, uint32_t generation) {
    return (generation << 8) | (index + 1U);
}

static tcp_connection_t *find_socket(uint32_t pid, uint32_t socket_id,
                                     uint32_t *index_out) {
    uint32_t slot = socket_id & 0xFFU;
    uint32_t generation = socket_id >> 8;
    if (slot == 0U || slot > ASTEROID_TCP_CONNECTION_MAX ||
        generation == 0U) return 0;
    uint32_t index = slot - 1U;
    tcp_connection_t *connection = &connections[index];
    if (!connection->active || connection->generation != generation ||
        connection->socket_id != socket_id || connection->owner_pid != pid)
        return 0;
    if (index_out != 0) *index_out = index;
    return connection;
}

static tcp_listener_t *find_listener(uint32_t pid, uint16_t port) {
    for (uint32_t i = 0; i < ASTEROID_TCP_LISTENER_MAX; ++i)
        if (listeners[i].active && listeners[i].owner_pid == pid &&
            listeners[i].port == port) return &listeners[i];
    return 0;
}

static tcp_connection_t *find_tuple(uint32_t local_ip, uint16_t local_port,
                                    uint32_t remote_ip, uint16_t remote_port,
                                    uint32_t *index_out) {
    for (uint32_t i = 0; i < ASTEROID_TCP_CONNECTION_MAX; ++i) {
        tcp_connection_t *c = &connections[i];
        if (c->active && c->local_ip == local_ip &&
            c->local_port == local_port && c->remote_ip == remote_ip &&
            c->remote_port == remote_port) {
            if (index_out != 0) *index_out = i;
            return c;
        }
    }
    return 0;
}

static void remember_pending(tcp_connection_t *c, uint32_t sequence,
                             uint32_t acknowledgement, uint16_t flags,
                             const uint8_t *payload, uint16_t length,
                             uint64_t now) {
    c->pending = true;
    c->pending_sequence = sequence;
    c->pending_acknowledgement = acknowledgement;
    c->pending_flags = flags;
    c->pending_length = length;
    for (uint32_t i = 0; i < length; ++i) c->pending_payload[i] = payload[i];
    c->retries = 0U;
    c->retransmit_deadline = now + TCP_RTO_TICKS;
}

static bool transmit_pending(tcp_connection_t *c) {
    return send_segment(c, c->pending_sequence, c->pending_acknowledgement,
                        c->pending_flags, c->pending_payload,
                        c->pending_length);
}

static bool next_initial_sequence(uint32_t *sequence) {
    return asteroid_random_u32(sequence);
}

void asteroid_tcp_stack_init(void) {
    debug_stats = (asteroid_tcp_debug_stats_t){0};
    for (uint32_t i = 0; i < ASTEROID_TCP_LISTENER_MAX; ++i)
        listeners[i] = (tcp_listener_t){0};
    for (uint32_t i = 0; i < ASTEROID_TCP_CONNECTION_MAX; ++i) {
        connections[i] = (tcp_connection_t){0};
        if (generations[i] == 0U) generations[i] = 1U;
    }
}

bool asteroid_tcp_listen_process(uint32_t pid, uint16_t port) {
    if (pid <= 1U || port == 0U || !asteroid_random_is_ready()) return false;
    for (uint32_t i = 0; i < ASTEROID_TCP_LISTENER_MAX; ++i)
        if (listeners[i].active && listeners[i].port == port) return false;
    for (uint32_t i = 0; i < ASTEROID_TCP_LISTENER_MAX; ++i) {
        if (!listeners[i].active) {
            listeners[i] = (tcp_listener_t){true, pid, port};
            return true;
        }
    }
    return false;
}

int32_t asteroid_tcp_connect_process(uint32_t pid, uint16_t local_port,
                                     uint32_t remote_ipv4, uint16_t remote_port,
                                     uint32_t *socket_id) {
    if (pid <= 1U || local_port == 0U || remote_port == 0U ||
        remote_ipv4 == 0U || socket_id == 0) return -22;
    if (!asteroid_random_is_ready()) return -19;
    for (uint32_t i = 0; i < ASTEROID_TCP_LISTENER_MAX; ++i)
        if (listeners[i].active && listeners[i].port == local_port) return -98;
    for (uint32_t i = 0; i < ASTEROID_TCP_CONNECTION_MAX; ++i)
        if (connections[i].active && connections[i].local_port == local_port)
            return -98;
    uint8_t remote_ip[4] = {
        (uint8_t)(remote_ipv4 >> 24), (uint8_t)(remote_ipv4 >> 16),
        (uint8_t)(remote_ipv4 >> 8), (uint8_t)remote_ipv4
    };
    uint8_t local_ip[4], mask[4];
    if (!asteroid_net_get_ipv4(local_ip, mask)) return -19;
    for (uint32_t i = 0; i < 4U; ++i)
        if ((remote_ip[i] & mask[i]) != (local_ip[i] & mask[i])) return -101;
    uint8_t remote_mac[6];
    if (!asteroid_net_arp_lookup(remote_ip, remote_mac)) {
        int32_t arp_result = asteroid_net_arp_request(remote_ipv4);
        return arp_result == 0 ? -11 : arp_result;
    }
    uint32_t index = 0U;
    tcp_connection_t *c = allocate_connection(&index);
    if (c == 0) return -12;
    uint32_t generation = generations[index];
    if (generation == 0U) generation = generations[index] = 1U;
    uint64_t now = asteroid_timer_ticks();
    uint32_t initial_sequence = 0U;
    if (!next_initial_sequence(&initial_sequence)) {
        clear_connection(index);
        return -19;
    }
    *c = (tcp_connection_t){
        .active = true,
        .accepted = true,
        .generation = generation,
        .socket_id = make_socket_id(index, generation),
        .owner_pid = pid,
        .local_port = local_port,
        .remote_port = remote_port,
        .local_ip = address_to_u32(local_ip),
        .remote_ip = remote_ipv4,
        .state = TCP_STATE_SYN_SENT,
        .snd_una = initial_sequence,
        .snd_nxt = initial_sequence + 1U,
        .last_activity = now
    };
    for (uint32_t i = 0; i < 6U; ++i) c->remote_mac[i] = remote_mac[i];
    if (!send_segment(c, initial_sequence, 0U, TCP_FLAG_SYN, 0, 0U)) {
        clear_connection(index);
        return -13;
    }
    remember_pending(c, initial_sequence, 0U, TCP_FLAG_SYN, 0, 0U, now);
    *socket_id = c->socket_id;
    return 0;
}

bool asteroid_tcp_unlisten_process(uint32_t pid, uint16_t port) {
    if (pid <= 1U || port == 0U) return false;
    tcp_listener_t *listener = find_listener(pid, port);
    if (listener == 0) return false;
    *listener = (tcp_listener_t){0};
    for (uint32_t i = 0; i < ASTEROID_TCP_CONNECTION_MAX; ++i)
        if (connections[i].active && connections[i].owner_pid == pid &&
            connections[i].listener_port == port &&
            !connections[i].accepted) clear_connection(i);
    return true;
}

int32_t asteroid_tcp_accept_process(uint32_t pid, uint16_t port,
                                    uint32_t *socket_id) {
    if (pid <= 1U || port == 0U || socket_id == 0 ||
        find_listener(pid, port) == 0) return -9;
    for (uint32_t i = 0; i < ASTEROID_TCP_CONNECTION_MAX; ++i) {
        tcp_connection_t *c = &connections[i];
        if (c->active && c->owner_pid == pid &&
            c->listener_port == port && c->state == TCP_STATE_ESTABLISHED &&
            !c->accepted) {
            c->accepted = true;
            *socket_id = c->socket_id;
            return 0;
        }
    }
    return -11;
}

int32_t asteroid_tcp_status_process(uint32_t pid, uint32_t socket_id) {
    tcp_connection_t *c = find_socket(pid, socket_id, 0);
    if (c == 0) return -9;
    uint32_t status = 0U;
    if (c->state == TCP_STATE_ESTABLISHED ||
        c->state == TCP_STATE_CLOSE_WAIT ||
        c->state == TCP_STATE_FIN_WAIT_1 ||
        c->state == TCP_STATE_FIN_WAIT_2 ||
        c->state == TCP_STATE_LAST_ACK ||
        c->state == TCP_STATE_TIME_WAIT)
        status |= 0x01U; /* connected / handshake completed */
    if (c->receive_length != 0U) status |= 0x02U; /* readable */
    if (c->state == TCP_STATE_ESTABLISHED && !c->pending &&
        c->remote_window != 0U)
        status |= 0x04U; /* writable without blocking */
    if (c->state == TCP_STATE_CLOSE_WAIT ||
        c->state == TCP_STATE_FIN_WAIT_1 ||
        c->state == TCP_STATE_FIN_WAIT_2 ||
        c->state == TCP_STATE_LAST_ACK ||
        c->state == TCP_STATE_TIME_WAIT)
        status |= 0x08U; /* peer sent FIN or local close is in progress */
    return status;
}

int32_t asteroid_tcp_send_process(uint32_t pid, uint32_t socket_id,
                                  const uint8_t *payload, uint32_t length) {
    tcp_connection_t *c = find_socket(pid, socket_id, 0);
    if (c == 0) return -9;
    if (!c->accepted || c->state != TCP_STATE_ESTABLISHED) return -107;
    if (length == 0U || length > ASTEROID_TCP_BUFFER_MAX || payload == 0)
        return -22;
    if (c->pending || c->remote_window == 0U) return -11;
    uint32_t send_length = length;
    if (send_length > c->remote_window) send_length = c->remote_window;
    uint64_t now = asteroid_timer_ticks();
    if (!send_segment(c, c->snd_nxt, c->rcv_nxt,
                      TCP_FLAG_ACK | TCP_FLAG_PSH, payload,
                      (uint16_t)send_length)) return -13;
    remember_pending(c, c->snd_nxt, c->rcv_nxt,
                     TCP_FLAG_ACK | TCP_FLAG_PSH, payload,
                     (uint16_t)send_length, now);
    c->snd_nxt += send_length;
    c->last_activity = now;
    return (int32_t)send_length;
}

int32_t asteroid_tcp_receive_process(uint32_t pid, uint32_t socket_id,
                                     uint8_t *buffer, uint32_t capacity) {
    tcp_connection_t *c = find_socket(pid, socket_id, 0);
    if (c == 0) return -9;
    if (!c->accepted || buffer == 0 || capacity == 0U) return -22;
    if (c->receive_length == 0U) return -11;
    uint32_t count = c->receive_length < capacity
        ? c->receive_length : capacity;
    for (uint32_t i = 0; i < count; ++i) buffer[i] = c->receive_buffer[i];
    for (uint32_t i = count; i < c->receive_length; ++i)
        c->receive_buffer[i - count] = c->receive_buffer[i];
    c->receive_length = (uint16_t)(c->receive_length - count);
    /* Advertise the newly freed receive-buffer space to the peer. */
    (void)send_ack(c);
    return (int32_t)count;
}

int32_t asteroid_tcp_close_process_socket(uint32_t pid, uint32_t socket_id) {
    uint32_t index;
    tcp_connection_t *c = find_socket(pid, socket_id, &index);
    if (c == 0) return -9;
    if (c->pending) return -11;
    if (c->state != TCP_STATE_ESTABLISHED &&
        c->state != TCP_STATE_CLOSE_WAIT) {
        clear_connection(index);
        return 0;
    }
    uint64_t now = asteroid_timer_ticks();
    uint16_t flags = TCP_FLAG_FIN | TCP_FLAG_ACK;
    if (!send_segment(c, c->snd_nxt, c->rcv_nxt, flags, 0, 0U)) return -13;
    remember_pending(c, c->snd_nxt, c->rcv_nxt, flags, 0, 0U, now);
    ++c->snd_nxt;
    c->state = c->state == TCP_STATE_CLOSE_WAIT
        ? TCP_STATE_LAST_ACK : TCP_STATE_FIN_WAIT_1;
    c->last_activity = now;
    return 0;
}

void asteroid_tcp_close_process(uint32_t pid) {
    if (pid <= 1U) return;
    for (uint32_t i = 0; i < ASTEROID_TCP_LISTENER_MAX; ++i)
        if (listeners[i].active && listeners[i].owner_pid == pid)
            listeners[i] = (tcp_listener_t){0};
    for (uint32_t i = 0; i < ASTEROID_TCP_CONNECTION_MAX; ++i)
        if (connections[i].active && connections[i].owner_pid == pid)
            clear_connection(i);
}

void asteroid_tcp_stack_input(const asteroid_ipv4_packet_t *ip,
                              const uint8_t source_mac[6],
                              const asteroid_tcp_packet_t *tcp,
                              const uint8_t *payload) {
    if (ip == 0 || source_mac == 0 || tcp == 0 ||
        tcp->header_length < 20U || tcp->header_length > 60U ||
        (tcp->header_length & 3U) != 0U ||
        (tcp->payload_length != 0U && payload == 0) ||
        tcp->payload_length > ASTEROID_TCP_BUFFER_MAX) return;
    uint32_t local_ip = address_to_u32(ip->destination);
    uint32_t remote_ip = address_to_u32(ip->source);
    if (tcp->destination_port == 40000U) {
        ++debug_stats.inbound_test_packets;
        debug_stats.last_remote_ip = remote_ip;
        debug_stats.last_remote_port = tcp->source_port;
        debug_stats.last_local_port = tcp->destination_port;
        debug_stats.last_flags = tcp->flags;
        debug_stats.last_acknowledgement = tcp->acknowledgement;
    }
    uint64_t now = asteroid_timer_ticks();
    uint32_t index = 0U;
    tcp_connection_t *c = find_tuple(local_ip, tcp->destination_port,
        remote_ip, tcp->source_port, &index);

    if (c == 0) {
        if (tcp->destination_port == 40000U) ++debug_stats.tuple_misses;
        if ((tcp->flags & (TCP_FLAG_SYN | TCP_FLAG_ACK |
                           TCP_FLAG_FIN | TCP_FLAG_RST)) != TCP_FLAG_SYN)
            return;
        tcp_listener_t *listener = 0;
        for (uint32_t i = 0; i < ASTEROID_TCP_LISTENER_MAX; ++i)
            if (listeners[i].active &&
                listeners[i].port == tcp->destination_port) {
                listener = &listeners[i];
                break;
            }
        if (listener == 0) return;
        c = allocate_connection(&index);
        if (c == 0) return;
        uint32_t generation = generations[index];
        if (generation == 0U) generation = generations[index] = 1U;
        uint8_t local[4], mask[4];
        if (!asteroid_net_get_ipv4(local, mask)) {
            c->active = false;
            return;
        }
        (void)mask;
        uint32_t server_isn = 0U;
        if (!next_initial_sequence(&server_isn)) {
            clear_connection(index);
            return;
        }
        *c = (tcp_connection_t){
            .active = true,
            .generation = generation,
            .socket_id = make_socket_id(index, generation),
            .owner_pid = listener->owner_pid,
            .listener_port = listener->port,
            .local_port = tcp->destination_port,
            .remote_port = tcp->source_port,
            .local_ip = address_to_u32(local),
            .remote_ip = remote_ip,
            .state = TCP_STATE_SYN_RECEIVED,
            .snd_una = server_isn,
            .snd_nxt = server_isn + 1U,
            .rcv_nxt = tcp->sequence + 1U,
            .last_activity = now
        };
        for (uint32_t i = 0; i < 6U; ++i) c->remote_mac[i] = source_mac[i];
        if (!send_segment(c, server_isn, c->rcv_nxt,
                          TCP_FLAG_SYN | TCP_FLAG_ACK, 0, 0U)) {
            clear_connection(index);
            return;
        }
        remember_pending(c, server_isn, c->rcv_nxt,
                         TCP_FLAG_SYN | TCP_FLAG_ACK, 0, 0U, now);
        return;
    }

    for (uint32_t i = 0; i < 6U; ++i) {
        if (c->remote_mac[i] != source_mac[i]) {
            if (tcp->destination_port == 40000U)
                ++debug_stats.remote_mac_mismatches;
            return;
        }
    }
    c->last_activity = now;
    if (c->state == TCP_STATE_SYN_SENT) {
        if (tcp->destination_port == 40000U &&
            (tcp->flags & (TCP_FLAG_SYN | TCP_FLAG_ACK)) ==
                (TCP_FLAG_SYN | TCP_FLAG_ACK)) {
            ++debug_stats.synack_packets;
            debug_stats.expected_acknowledgement = c->snd_nxt;
            if (tcp->acknowledgement != c->snd_nxt)
                ++debug_stats.synack_ack_mismatches;
        }
        if (tcp->destination_port == 40000U &&
            (tcp->flags & TCP_FLAG_RST) != 0U)
            ++debug_stats.rst_packets;
        if ((tcp->flags & (TCP_FLAG_RST | TCP_FLAG_ACK)) ==
                (TCP_FLAG_RST | TCP_FLAG_ACK) &&
            tcp->acknowledgement == c->snd_nxt) {
            clear_connection(index);
            return;
        }
        if ((tcp->flags & (TCP_FLAG_SYN | TCP_FLAG_ACK | TCP_FLAG_FIN |
                           TCP_FLAG_RST)) == (TCP_FLAG_SYN | TCP_FLAG_ACK) &&
            tcp->acknowledgement == c->snd_nxt) {
            c->rcv_nxt = tcp->sequence + 1U;
            if (!send_ack(c)) {
                if (tcp->destination_port == 40000U)
                    ++debug_stats.ack_send_failures;
                return;
            }
            c->snd_una = tcp->acknowledgement;
            c->remote_window = tcp->window;
            c->pending = false;
            c->state = TCP_STATE_ESTABLISHED;
        }
        return;
    }
    if ((tcp->flags & TCP_FLAG_RST) != 0U) {
        if (tcp->sequence == c->rcv_nxt) clear_connection(index);
        else (void)send_ack(c);
        return;
    }
    if (c->state == TCP_STATE_SYN_RECEIVED) {
        if ((tcp->flags & TCP_FLAG_SYN) != 0U &&
            (tcp->flags & TCP_FLAG_ACK) == 0U &&
            tcp->sequence + 1U == c->rcv_nxt) {
            (void)transmit_pending(c);
            c->retransmit_deadline = now + TCP_RTO_TICKS;
            return;
        }
        if ((tcp->flags & TCP_FLAG_ACK) == 0U ||
            tcp->sequence != c->rcv_nxt ||
            tcp->acknowledgement != c->snd_nxt) return;
        c->pending = false;
        c->snd_una = tcp->acknowledgement;
        c->remote_window = tcp->window;
        c->state = TCP_STATE_ESTABLISHED;
        /* Continue processing: the third handshake ACK may carry data. */
    }
    if (c->state == TCP_STATE_TIME_WAIT) {
        if ((tcp->flags & TCP_FLAG_FIN) != 0U) (void)send_ack(c);
        c->time_wait_deadline = now + TCP_TIME_WAIT_TICKS;
        return;
    }

    if (tcp->sequence != c->rcv_nxt) {
        (void)send_ack(c);
        return;
    }
    if ((tcp->payload_length != 0U || (tcp->flags & TCP_FLAG_FIN) != 0U) &&
        (tcp->flags & TCP_FLAG_ACK) == 0U) return;
    if (tcp->payload_length != 0U && c->state != TCP_STATE_ESTABLISHED) {
        (void)send_ack(c);
        return;
    }
    if ((tcp->flags & TCP_FLAG_ACK) != 0U) {
        if ((int32_t)(tcp->acknowledgement - c->snd_una) < 0 ||
            (int32_t)(tcp->acknowledgement - c->snd_nxt) > 0) return;
        if (c->pending && tcp->acknowledgement == c->snd_nxt) {
            uint16_t completed_flags = c->pending_flags;
            c->pending = false;
            c->snd_una = tcp->acknowledgement;
            c->retries = 0U;
            if ((completed_flags & TCP_FLAG_FIN) != 0U) {
                if (c->state == TCP_STATE_FIN_WAIT_1)
                    c->state = TCP_STATE_FIN_WAIT_2;
                else if (c->state == TCP_STATE_LAST_ACK) {
                    clear_connection(index);
                    return;
                }
            }
        }
    }
    c->remote_window = tcp->window;

    if (tcp->payload_length != 0U) {
        if (tcp->sequence != c->rcv_nxt ||
            tcp->payload_length > ASTEROID_TCP_BUFFER_MAX - c->receive_length) {
            (void)send_ack(c);
            return;
        }
        for (uint32_t i = 0; i < tcp->payload_length; ++i)
            c->receive_buffer[c->receive_length + i] = payload[i];
        c->receive_length = (uint16_t)(c->receive_length + tcp->payload_length);
        c->rcv_nxt += tcp->payload_length;
        (void)send_ack(c);
    }

    if ((tcp->flags & TCP_FLAG_FIN) != 0U) {
        uint32_t fin_sequence = tcp->sequence + tcp->payload_length;
        if (fin_sequence != c->rcv_nxt) {
            (void)send_ack(c);
            return;
        }
        ++c->rcv_nxt;
        (void)send_ack(c);
        if (c->state == TCP_STATE_FIN_WAIT_1 ||
            c->state == TCP_STATE_FIN_WAIT_2) {
            c->state = TCP_STATE_TIME_WAIT;
            c->time_wait_deadline = now + TCP_TIME_WAIT_TICKS;
        } else if (c->state == TCP_STATE_ESTABLISHED) {
            c->state = TCP_STATE_CLOSE_WAIT;
        }
    }
}

void asteroid_tcp_stack_tick(void) {
    uint64_t now = asteroid_timer_ticks();
    for (uint32_t i = 0; i < ASTEROID_TCP_CONNECTION_MAX; ++i) {
        tcp_connection_t *c = &connections[i];
        if (!c->active) continue;
        if (c->state == TCP_STATE_TIME_WAIT) {
            if (now >= c->time_wait_deadline) clear_connection(i);
            continue;
        }
        if (c->pending && now >= c->retransmit_deadline) {
            if (c->retries >= ASTEROID_TCP_RETRANSMIT_MAX) {
                clear_connection(i);
                continue;
            }
            (void)transmit_pending(c);
            ++c->retries;
            uint64_t backoff = TCP_RTO_TICKS << c->retries;
            c->retransmit_deadline = now > UINT64_MAX - backoff
                ? UINT64_MAX : now + backoff;
        } else if (!c->pending && now >= c->last_activity &&
                   now - c->last_activity >= TCP_IDLE_TIMEOUT_TICKS) {
            clear_connection(i);
        }
    }
}

void asteroid_tcp_stack_get_debug_stats(asteroid_tcp_debug_stats_t *stats) {
    if (stats != 0) *stats = debug_stats;
}

uint32_t asteroid_tcp_connection_count(void) {
    uint32_t count = 0U;
    for (uint32_t i = 0; i < ASTEROID_TCP_CONNECTION_MAX; ++i)
        if (connections[i].active) ++count;
    return count;
}
