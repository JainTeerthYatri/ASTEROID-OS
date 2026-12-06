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

static bool tcp_initial_syn(uint16_t flags) {
    return (flags & TCP_SYN) != 0U &&
           (flags & (TCP_ACK | TCP_FIN | TCP_RST)) == 0U;
}

static asteroid_conntrack_result_t process_tcp(
    asteroid_firewall_direction_t direction,
    const asteroid_firewall_packet_info_t *packet,
    bool policy_allow) {
    bool forward = false;
    connection_entry_t *entry = find_entry(direction, packet, &forward);
    uint64_t now = packet->now_ticks;
    uint16_t flags = packet->tcp_flags;

    if (entry == 0) {
        if (!policy_allow) return ASTEROID_CONNTRACK_NOT_TRACKED;
        if (!tcp_initial_syn(flags)) return ASTEROID_CONNTRACK_DROP;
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
            .expires_at = deadline(now, TCP_HANDSHAKE_TIMEOUT_TICKS)
        };
        return ASTEROID_CONNTRACK_ALLOW;
    }

    switch (entry->state) {
        case ENTRY_TCP_SYN_SENT:
            if (forward && tcp_initial_syn(flags) &&
                packet->tcp_sequence == entry->client_sequence) {
                entry->expires_at = deadline(now, TCP_HANDSHAKE_TIMEOUT_TICKS);
                return ASTEROID_CONNTRACK_ALLOW;
            }
            if (!forward && (flags & (TCP_SYN | TCP_ACK)) ==
                            (TCP_SYN | TCP_ACK) &&
                (flags & (TCP_FIN | TCP_RST)) == 0U &&
                packet->tcp_acknowledgement ==
                    entry->client_sequence + 1U) {
                entry->server_sequence = packet->tcp_sequence;
                entry->state = ENTRY_TCP_SYN_RECEIVED;
                entry->expires_at = deadline(now, TCP_HANDSHAKE_TIMEOUT_TICKS);
                return ASTEROID_CONNTRACK_ALLOW;
            }
            return ASTEROID_CONNTRACK_DROP;

        case ENTRY_TCP_SYN_RECEIVED:
            if (!forward && (flags & (TCP_SYN | TCP_ACK)) ==
                            (TCP_SYN | TCP_ACK) &&
                packet->tcp_sequence == entry->server_sequence &&
                packet->tcp_acknowledgement ==
                    entry->client_sequence + 1U) {
                entry->expires_at = deadline(now, TCP_HANDSHAKE_TIMEOUT_TICKS);
                return ASTEROID_CONNTRACK_ALLOW;
            }
            if (forward && (flags & TCP_ACK) != 0U &&
                (flags & (TCP_SYN | TCP_FIN | TCP_RST)) == 0U &&
                packet->tcp_sequence == entry->client_sequence + 1U &&
                packet->tcp_acknowledgement ==
                    entry->server_sequence + 1U) {
                entry->state = ENTRY_TCP_ESTABLISHED;
                entry->expires_at = deadline(now,
                    TCP_ESTABLISHED_TIMEOUT_TICKS);
                return ASTEROID_CONNTRACK_ALLOW;
            }
            return ASTEROID_CONNTRACK_DROP;

        case ENTRY_TCP_ESTABLISHED:
            if ((flags & TCP_RST) != 0U) {
                clear_entry(entry);
                return ASTEROID_CONNTRACK_ALLOW;
            }
            if ((flags & TCP_SYN) != 0U) return ASTEROID_CONNTRACK_DROP;
            if ((flags & TCP_FIN) != 0U) {
                entry->state = ENTRY_TCP_CLOSING;
                entry->fin_mask |= forward ? 1U : 2U;
                entry->expires_at = deadline(now, TCP_CLOSING_TIMEOUT_TICKS);
            } else {
                entry->expires_at = deadline(now,
                    TCP_ESTABLISHED_TIMEOUT_TICKS);
            }
            return ASTEROID_CONNTRACK_ALLOW;

        case ENTRY_TCP_CLOSING:
            if ((flags & TCP_RST) != 0U) {
                clear_entry(entry);
                return ASTEROID_CONNTRACK_ALLOW;
            }
            if ((flags & (TCP_ACK | TCP_FIN)) == 0U ||
                (flags & TCP_SYN) != 0U) return ASTEROID_CONNTRACK_DROP;
            if ((flags & TCP_FIN) != 0U)
                entry->fin_mask |= forward ? 1U : 2U;
            entry->expires_at = deadline(now, TCP_CLOSING_TIMEOUT_TICKS);
            return ASTEROID_CONNTRACK_ALLOW;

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
