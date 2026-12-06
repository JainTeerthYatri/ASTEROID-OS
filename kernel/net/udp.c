#include <asteroid/udp.h>

typedef struct {
    bool used;
    asteroid_udp_user_datagram_t datagram;
} udp_queued_datagram_t;

typedef struct {
    bool active;
    bool user_owned;
    uint16_t port;
    uint32_t owner_pid;
    asteroid_udp_receive_fn receive;
    void *context;
    uint8_t queue_head;
    uint8_t queue_count;
    udp_queued_datagram_t queue[ASTEROID_UDP_USER_QUEUE_DEPTH];
} udp_endpoint_t;

static udp_endpoint_t endpoints[ASTEROID_UDP_ENDPOINT_CAPACITY];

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

bool asteroid_udp_bind(uint16_t port, asteroid_udp_receive_fn receive,
                       void *context) {
    if (port == 0U || receive == 0) return false;
    uint32_t free_slot = ASTEROID_UDP_ENDPOINT_CAPACITY;
    for (uint32_t i = 0; i < ASTEROID_UDP_ENDPOINT_CAPACITY; ++i) {
        if (endpoints[i].active && endpoints[i].port == port) return false;
        if (!endpoints[i].active && free_slot == ASTEROID_UDP_ENDPOINT_CAPACITY)
            free_slot = i;
    }
    if (free_slot == ASTEROID_UDP_ENDPOINT_CAPACITY) return false;
    endpoints[free_slot] = (udp_endpoint_t){0};
    endpoints[free_slot].active = true;
    endpoints[free_slot].port = port;
    endpoints[free_slot].receive = receive;
    endpoints[free_slot].context = context;
    return true;
}

bool asteroid_udp_unbind(uint16_t port) {
    if (port == 0U) return false;
    for (uint32_t i = 0; i < ASTEROID_UDP_ENDPOINT_CAPACITY; ++i) {
        if (endpoints[i].active && endpoints[i].port == port) {
            endpoints[i] = (udp_endpoint_t){0};
            return true;
        }
    }
    return false;
}

bool asteroid_udp_deliver(const uint8_t source_ipv4[4],
                          uint16_t source_port, uint16_t destination_port,
                          const uint8_t *payload, uint32_t payload_length) {
    if (source_ipv4 == 0 || source_port == 0U || destination_port == 0U ||
        (payload_length != 0U && payload == 0)) return false;
    uint32_t source = ((uint32_t)source_ipv4[0] << 24) |
                      ((uint32_t)source_ipv4[1] << 16) |
                      ((uint32_t)source_ipv4[2] << 8) | source_ipv4[3];
    for (uint32_t i = 0; i < ASTEROID_UDP_ENDPOINT_CAPACITY; ++i) {
        udp_endpoint_t *endpoint = &endpoints[i];
        if (!endpoint->active || endpoint->port != destination_port) continue;
        if (endpoint->user_owned) {
            if (payload_length > ASTEROID_UDP_USER_PAYLOAD_MAX ||
                endpoint->queue_count >= ASTEROID_UDP_USER_QUEUE_DEPTH)
                return false;
            uint32_t slot = (endpoint->queue_head + endpoint->queue_count) %
                            ASTEROID_UDP_USER_QUEUE_DEPTH;
            asteroid_udp_user_datagram_t *d = &endpoint->queue[slot].datagram;
            d->source_ipv4 = source;
            d->source_port = source_port;
            d->payload_length = (uint16_t)payload_length;
            for (uint32_t j = 0; j < payload_length; ++j) d->payload[j] = payload[j];
            endpoint->queue[slot].used = true;
            ++endpoint->queue_count;
            return true;
        }
        asteroid_udp_receive_fn callback = endpoint->receive;
        void *context = endpoint->context;
        if (callback == 0) return false;
        callback(source, source_port, payload, payload_length, context);
        return true;
    }
    return false;
}

bool asteroid_udp_bind_process(uint32_t pid, uint16_t port) {
    if (pid <= 1U || port == 0U) return false;
    uint32_t free_slot = ASTEROID_UDP_ENDPOINT_CAPACITY;
    for (uint32_t i = 0; i < ASTEROID_UDP_ENDPOINT_CAPACITY; ++i) {
        if (endpoints[i].active && endpoints[i].port == port) return false;
        if (!endpoints[i].active && free_slot == ASTEROID_UDP_ENDPOINT_CAPACITY)
            free_slot = i;
    }
    if (free_slot == ASTEROID_UDP_ENDPOINT_CAPACITY) return false;
    endpoints[free_slot] = (udp_endpoint_t){
        .active = true, .user_owned = true, .port = port, .owner_pid = pid
    };
    return true;
}

bool asteroid_udp_unbind_process(uint32_t pid, uint16_t port) {
    if (pid <= 1U || port == 0U) return false;
    for (uint32_t i = 0; i < ASTEROID_UDP_ENDPOINT_CAPACITY; ++i) {
        if (endpoints[i].active && endpoints[i].user_owned &&
            endpoints[i].owner_pid == pid && endpoints[i].port == port) {
            endpoints[i] = (udp_endpoint_t){0};
            return true;
        }
    }
    return false;
}

void asteroid_udp_close_process(uint32_t pid) {
    if (pid <= 1U) return;
    for (uint32_t i = 0; i < ASTEROID_UDP_ENDPOINT_CAPACITY; ++i)
        if (endpoints[i].active && endpoints[i].user_owned &&
            endpoints[i].owner_pid == pid)
            endpoints[i] = (udp_endpoint_t){0};
}

bool asteroid_udp_process_owns_port(uint32_t pid, uint16_t port) {
    if (pid <= 1U || port == 0U) return false;
    for (uint32_t i = 0; i < ASTEROID_UDP_ENDPOINT_CAPACITY; ++i)
        if (endpoints[i].active && endpoints[i].user_owned &&
            endpoints[i].owner_pid == pid && endpoints[i].port == port)
            return true;
    return false;
}

int32_t asteroid_udp_receive_process(uint32_t pid,
                                     asteroid_udp_user_datagram_t *datagram) {
    if (pid <= 1U || datagram == 0) return -9;
    bool bound = false;
    for (uint32_t i = 0; i < ASTEROID_UDP_ENDPOINT_CAPACITY; ++i) {
        udp_endpoint_t *endpoint = &endpoints[i];
        if (!endpoint->active || !endpoint->user_owned ||
            endpoint->owner_pid != pid) continue;
        bound = true;
        if (endpoint->queue_count == 0U) continue;
        udp_queued_datagram_t *queued = &endpoint->queue[endpoint->queue_head];
        if (!queued->used) return -5;
        *datagram = queued->datagram;
        *queued = (udp_queued_datagram_t){0};
        endpoint->queue_head = (uint8_t)((endpoint->queue_head + 1U) %
                                         ASTEROID_UDP_USER_QUEUE_DEPTH);
        --endpoint->queue_count;
        return 0;
    }
    return bound ? -11 : -9;
}
