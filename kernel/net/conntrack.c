#include <asteroid/conntrack.h>

#define UDP_IDLE_TIMEOUT_TICKS       3000ULL
#define TCP_HANDSHAKE_TIMEOUT_TICKS  6000ULL
#define TCP_ESTABLISHED_TIMEOUT_TICKS 7200000ULL
#define TCP_CLOSING_TIMEOUT_TICKS    12000ULL

#define TCP_FIN 0x001U
#define TCP_SYN 0x002U
#define TCP_RST 0x004U
#define TCP_ACK 0x010U

typedef enum {
    ENTRY_UNUSED = 0,
    ENTRY_UDP,
    ENTRY_TCP_SYN_SENT,
    ENTRY_TCP_SYN_RECEIVED,
    ENTRY_TCP_ESTABLISHED,
    ENTRY_TCP_CLOSING
} entry_state_t;

typedef struct {
    entry_state_t state;
    asteroid_firewall_direction_t origin_direction;
    uint32_t source_ipv4;
    uint32_t destination_ipv4;
    uint16_t source_port;
    uint16_t destination_port;
    uint8_t protocol;
    uint8_t fin_mask;
    uint32_t client_sequence;
    uint32_t server_sequence;
    uint32_t client_next_sequence;
    uint32_t server_next_sequence;
    uint16_t client_window;
    uint16_t server_window;
    uint64_t expires_at;
} connection_entry_t;

static connection_entry_t entries[ASTEROID_CONNTRACK_MAX];

static uint64_t deadline(uint64_t now, uint64_t timeout) {
    return now > UINT64_MAX - timeout ? UINT64_MAX : now + timeout;
}

static void clear_entry(connection_entry_t *entry) {
    *entry = (connection_entry_t){0};
}

void asteroid_conntrack_reset(void) {
    for (uint32_t i = 0; i < ASTEROID_CONNTRACK_MAX; ++i)
        clear_entry(&entries[i]);
}

static void expire_entries(uint64_t now) {
    for (uint32_t i = 0; i < ASTEROID_CONNTRACK_MAX; ++i) {
        connection_entry_t *entry = &entries[i];
        if (entry->state != ENTRY_UNUSED && now >= entry->expires_at)
            clear_entry(entry);
    }
}

static bool tuple_matches(const connection_entry_t *entry,
                          asteroid_firewall_direction_t direction,
                          const asteroid_firewall_packet_info_t *packet,
                          bool *forward) {
    if (entry->protocol != packet->ip_protocol) return false;
    if (direction == entry->origin_direction) {
        *forward = true;
        return entry->source_ipv4 == packet->source_ipv4 &&
               entry->destination_ipv4 == packet->destination_ipv4 &&
               entry->source_port == packet->source_port &&
               entry->destination_port == packet->destination_port;
    }
    *forward = false;
    return entry->source_ipv4 == packet->destination_ipv4 &&
           entry->destination_ipv4 == packet->source_ipv4 &&
           entry->source_port == packet->destination_port &&
           entry->destination_port == packet->source_port;
}

static connection_entry_t *find_entry(
    asteroid_firewall_direction_t direction,
    const asteroid_firewall_packet_info_t *packet,
    bool *forward) {
    for (uint32_t i = 0; i < ASTEROID_CONNTRACK_MAX; ++i) {
        if (entries[i].state != ENTRY_UNUSED &&
            tuple_matches(&entries[i], direction, packet, forward))
            return &entries[i];
    }
    return 0;
}

static connection_entry_t *allocate_entry(void) {
    for (uint32_t i = 0; i < ASTEROID_CONNTRACK_MAX; ++i)
        if (entries[i].state == ENTRY_UNUSED) return &entries[i];
    return 0;
}

static bool tcp_initial_syn(const asteroid_firewall_packet_info_t *packet) {
    uint16_t flags = packet->tcp_flags;
    return (flags & TCP_SYN) != 0U &&
           (flags & (TCP_ACK | TCP_FIN | TCP_RST)) == 0U &&
           packet->tcp_payload_length == 0U;
}

static bool tcp_sequence_in_window(uint32_t sequence, uint32_t expected,
                                   uint16_t window, uint32_t payload_length,
                                   bool fin) {
    uint32_t span = payload_length + (fin ? 1U : 0U);
    uint32_t ahead = sequence - expected;
    if (ahead == 0U) return span <= window;
    if (ahead < 0x80000000U)
        return ahead <= window && span <= (uint32_t)window - ahead;
    uint32_t behind = expected - sequence;
    return behind <= window && span <= behind;
}

static bool tcp_ack_in_window(uint32_t acknowledgement, uint32_t expected,
                              uint16_t window) {
    return (uint32_t)(expected - acknowledgement) <= window;
}

static void tcp_advance_sequence(uint32_t *expected, uint32_t sequence,
                                 uint32_t payload_length, bool fin) {
    if (sequence == *expected)
        *expected += payload_length + (fin ? 1U : 0U);
}

static asteroid_conntrack_result_t process_tcp(
    asteroid_firewall_direction_t direction,
    const asteroid_firewall_packet_info_t *packet,
    bool policy_allow) {
    bool forward = false;
    connection_entry_t *entry = find_entry(direction, packet, &forward);
    uint64_t now = packet->now_ticks;
    uint16_t flags = packet->tcp_flags;
    bool fin = (flags & TCP_FIN) != 0U;

    if (entry == 0) {
        if (!policy_allow) return ASTEROID_CONNTRACK_NOT_TRACKED;
        if (!tcp_initial_syn(packet)) return ASTEROID_CONNTRACK_DROP;
        entry = allocate_entry();
        if (entry == 0) return ASTEROID_CONNTRACK_DROP;
        *entry = (connection_entry_t){
            .state = ENTRY_TCP_SYN_SENT,
            .origin_direction = direction,
            .source_ipv4 = packet->source_ipv4,
            .destination_ipv4 = packet->destination_ipv4,
            .source_port = packet->source_port,
            .destination_port = packet->destination_port,
            .protocol = 6U,
            .client_sequence = packet->tcp_sequence,
            .client_next_sequence = packet->tcp_sequence + 1U,
            .client_window = packet->tcp_window,
            .expires_at = deadline(now, TCP_HANDSHAKE_TIMEOUT_TICKS)
        };
        return ASTEROID_CONNTRACK_ALLOW;
    }

    switch (entry->state) {
        case ENTRY_TCP_SYN_SENT:
            if (!forward && (flags & (TCP_RST | TCP_ACK)) ==
                            (TCP_RST | TCP_ACK) &&
                flags == (TCP_RST | TCP_ACK) &&
                packet->tcp_payload_length == 0U &&
                packet->tcp_acknowledgement == entry->client_next_sequence) {
                clear_entry(entry);
                return ASTEROID_CONNTRACK_ALLOW;
            }
            if (forward && tcp_initial_syn(packet) &&
                packet->tcp_sequence == entry->client_sequence) {
                entry->client_window = packet->tcp_window;
                entry->expires_at = deadline(now, TCP_HANDSHAKE_TIMEOUT_TICKS);
                return ASTEROID_CONNTRACK_ALLOW;
            }
            if (!forward && (flags & (TCP_SYN | TCP_ACK)) ==
                            (TCP_SYN | TCP_ACK) &&
                (flags & (TCP_FIN | TCP_RST)) == 0U &&
                packet->tcp_payload_length == 0U &&
                packet->tcp_acknowledgement ==
                    entry->client_next_sequence) {
                entry->server_sequence = packet->tcp_sequence;
                entry->server_next_sequence = packet->tcp_sequence + 1U;
                entry->server_window = packet->tcp_window;
                entry->state = ENTRY_TCP_SYN_RECEIVED;
                entry->expires_at = deadline(now, TCP_HANDSHAKE_TIMEOUT_TICKS);
                return ASTEROID_CONNTRACK_ALLOW;
            }
            return ASTEROID_CONNTRACK_DROP;

        case ENTRY_TCP_SYN_RECEIVED:
            if ((flags & TCP_RST) != 0U &&
                (flags & ~(TCP_RST | TCP_ACK)) == 0U &&
                packet->tcp_payload_length == 0U) {
                uint32_t expected_sequence = forward
                    ? entry->client_next_sequence : entry->server_next_sequence;
                uint32_t expected_acknowledgement = forward
                    ? entry->server_next_sequence : entry->client_next_sequence;
                if (packet->tcp_sequence == expected_sequence &&
                    ((flags & TCP_ACK) == 0U ||
                     packet->tcp_acknowledgement == expected_acknowledgement)) {
                    clear_entry(entry);
                    return ASTEROID_CONNTRACK_ALLOW;
                }
            }
            if (!forward && (flags & (TCP_SYN | TCP_ACK)) ==
                            (TCP_SYN | TCP_ACK) &&
                (flags & (TCP_FIN | TCP_RST)) == 0U &&
                packet->tcp_payload_length == 0U &&
                packet->tcp_sequence == entry->server_sequence &&
                packet->tcp_acknowledgement ==
                    entry->client_next_sequence) {
                entry->server_window = packet->tcp_window;
                entry->expires_at = deadline(now, TCP_HANDSHAKE_TIMEOUT_TICKS);
                return ASTEROID_CONNTRACK_ALLOW;
            }
            if (forward && (flags & TCP_ACK) != 0U &&
                (flags & (TCP_SYN | TCP_FIN | TCP_RST)) == 0U &&
                packet->tcp_sequence == entry->client_next_sequence &&
                packet->tcp_acknowledgement ==
                    entry->server_next_sequence) {
                entry->state = ENTRY_TCP_ESTABLISHED;
                entry->client_window = packet->tcp_window;
                entry->expires_at = deadline(now,
                    TCP_ESTABLISHED_TIMEOUT_TICKS);
                /* Continue so a legal third-handshake ACK may carry data. */
            } else {
                return ASTEROID_CONNTRACK_DROP;
            }
            /* fall through */

        case ENTRY_TCP_ESTABLISHED:
        case ENTRY_TCP_CLOSING: {
            if ((flags & TCP_SYN) != 0U) return ASTEROID_CONNTRACK_DROP;
            uint32_t *expected_sequence = forward
                ? &entry->client_next_sequence : &entry->server_next_sequence;
            uint32_t other_expected = forward
                ? entry->server_next_sequence : entry->client_next_sequence;
            uint16_t receive_window = forward
                ? entry->server_window : entry->client_window;
            uint16_t ack_window = forward
                ? entry->client_window : entry->server_window;

            if ((flags & TCP_RST) != 0U) {
                if (!tcp_sequence_in_window(packet->tcp_sequence,
                        *expected_sequence, receive_window, 0U, false) ||
                    ((flags & TCP_ACK) != 0U &&
                     !tcp_ack_in_window(packet->tcp_acknowledgement,
                                        other_expected, ack_window)))
                    return ASTEROID_CONNTRACK_DROP;
                clear_entry(entry);
                return ASTEROID_CONNTRACK_ALLOW;
            }
            uint8_t direction_fin_bit = forward ? 1U : 2U;
            if ((entry->fin_mask & direction_fin_bit) != 0U &&
                (packet->tcp_payload_length != 0U || fin) &&
                (!fin || packet->tcp_sequence +
                    packet->tcp_payload_length + 1U != *expected_sequence))
                return ASTEROID_CONNTRACK_DROP;

            if ((flags & TCP_ACK) == 0U ||
                !tcp_sequence_in_window(packet->tcp_sequence,
                    *expected_sequence, receive_window,
                    packet->tcp_payload_length, fin) ||
                !tcp_ack_in_window(packet->tcp_acknowledgement,
                                   other_expected, ack_window))
                return ASTEROID_CONNTRACK_DROP;

            if (forward) entry->client_window = packet->tcp_window;
            else entry->server_window = packet->tcp_window;
            tcp_advance_sequence(expected_sequence, packet->tcp_sequence,
                                 packet->tcp_payload_length, fin);
            if (fin) {
                entry->state = ENTRY_TCP_CLOSING;
                entry->fin_mask |= forward ? 1U : 2U;
                entry->expires_at = deadline(now, TCP_CLOSING_TIMEOUT_TICKS);
            } else {
                entry->expires_at = deadline(now,
                    entry->state == ENTRY_TCP_CLOSING
                        ? TCP_CLOSING_TIMEOUT_TICKS
                        : TCP_ESTABLISHED_TIMEOUT_TICKS);
            }
            return ASTEROID_CONNTRACK_ALLOW;
        }

        default:
            clear_entry(entry);
            return ASTEROID_CONNTRACK_DROP;
    }
}

static asteroid_conntrack_result_t process_udp(
    asteroid_firewall_direction_t direction,
    const asteroid_firewall_packet_info_t *packet,
    bool policy_allow) {
    bool forward = false;
    connection_entry_t *entry = find_entry(direction, packet, &forward);
    if (entry != 0) {
        entry->expires_at = deadline(packet->now_ticks,
                                     UDP_IDLE_TIMEOUT_TICKS);
        return ASTEROID_CONNTRACK_ALLOW;
    }
    if (!policy_allow) return ASTEROID_CONNTRACK_NOT_TRACKED;
    entry = allocate_entry();
    if (entry == 0) return ASTEROID_CONNTRACK_DROP;
    *entry = (connection_entry_t){
        .state = ENTRY_UDP,
        .origin_direction = direction,
        .source_ipv4 = packet->source_ipv4,
        .destination_ipv4 = packet->destination_ipv4,
        .source_port = packet->source_port,
        .destination_port = packet->destination_port,
        .protocol = 17U,
        .expires_at = deadline(packet->now_ticks, UDP_IDLE_TIMEOUT_TICKS)
    };
    return ASTEROID_CONNTRACK_ALLOW;
}

asteroid_conntrack_result_t asteroid_conntrack_process(
    asteroid_firewall_direction_t direction,
    const asteroid_firewall_packet_info_t *packet,
    bool policy_allow) {
    if ((direction != ASTEROID_FIREWALL_INGRESS &&
         direction != ASTEROID_FIREWALL_EGRESS) || packet == 0 ||
        !packet->ipv4_valid) return ASTEROID_CONNTRACK_NOT_TRACKED;
    expire_entries(packet->now_ticks);
    if (packet->ip_protocol != 6U && packet->ip_protocol != 17U)
        return ASTEROID_CONNTRACK_NOT_TRACKED;
    if (!packet->ports_valid) return ASTEROID_CONNTRACK_DROP;
    if (packet->ip_protocol == 17U)
        return process_udp(direction, packet, policy_allow);
    return process_tcp(direction, packet, policy_allow);
}

uint32_t asteroid_conntrack_count(void) {
    uint32_t count = 0U;
    for (uint32_t i = 0; i < ASTEROID_CONNTRACK_MAX; ++i)
        if (entries[i].state != ENTRY_UNUSED) ++count;
    return count;
}
