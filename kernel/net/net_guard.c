#include <asteroid/net_guard.h>

#define RATE_BUCKET_COUNT 64U
#define RATE_BURST_TOKENS 256U
#define RATE_REFILL_PER_TICK 4U
#define RATE_IDLE_TIMEOUT_TICKS 6000ULL

typedef struct {
    bool used;
    uint32_t source_ipv4;
    uint8_t protocol;
    asteroid_firewall_direction_t direction;
    uint16_t tokens;
    uint64_t last_refill;
    uint64_t last_seen;
} rate_bucket_t;

static rate_bucket_t buckets[RATE_BUCKET_COUNT];
static asteroid_net_guard_stats_t statistics;
static bool interface_configured;
static uint32_t interface_ipv4;
static uint32_t interface_netmask;

static bool ipv4_unicast(uint32_t address);

static uint32_t address_to_u32(const uint8_t address[4]) {
    return ((uint32_t)address[0] << 24) | ((uint32_t)address[1] << 16) |
           ((uint32_t)address[2] << 8) | address[3];
}

static bool same_subnet(uint32_t address) {
    return !interface_configured ||
        ((address ^ interface_ipv4) & interface_netmask) == 0U;
}

static bool subnet_host_address(uint32_t address) {
    if (!same_subnet(address)) return false;
    if (!interface_configured) return true;
    uint32_t host_mask = ~interface_netmask;
    if (host_mask > 1U) {
        uint32_t host = address & host_mask;
        if (host == 0U || host == host_mask) return false;
    }
    return true;
}

bool asteroid_net_guard_configure_ipv4(const uint8_t local_ipv4[4],
                                       const uint8_t netmask[4]) {
    if (local_ipv4 == 0 || netmask == 0) return false;
    uint32_t address = address_to_u32(local_ipv4);
    if (!ipv4_unicast(address)) return false;
    bool saw_zero = false;
    for (uint32_t i = 0; i < 4U; ++i) {
        for (uint32_t bit = 0; bit < 8U; ++bit) {
            bool one = (netmask[i] & (uint8_t)(0x80U >> bit)) != 0U;
            if (!one) saw_zero = true;
            else if (saw_zero) return false;
        }
    }
    uint32_t mask_value = address_to_u32(netmask);
    if (mask_value == 0U) return false;
    interface_ipv4 = address;
    interface_netmask = mask_value;
    interface_configured = true;
    return true;
}

static void increment_saturating(uint64_t *value) {
    if (*value != UINT64_MAX) ++*value;
}

static bool ipv4_unicast(uint32_t address) {
    uint8_t first = (uint8_t)(address >> 24);
    if (address == 0U || address == UINT32_MAX) return false;
    if (first == 0U || first == 127U || first >= 224U) return false;
    return true;
}

void asteroid_net_guard_reset(void) {
    for (uint32_t i = 0; i < RATE_BUCKET_COUNT; ++i)
        buckets[i] = (rate_bucket_t){0};
    statistics = (asteroid_net_guard_stats_t){0};
}

bool asteroid_net_guard_validate(
    const asteroid_ethernet_frame_t *frame,
    const asteroid_firewall_packet_info_t *packet) {
    if (frame == 0 || packet == 0) {
        increment_saturating(&statistics.spoof_dropped);
        return false;
    }

    if (frame->ether_type == ASTEROID_NET_ETHERTYPE_IPV4) {
        if (!packet->ipv4_valid || !packet->source_address_valid ||
            !ipv4_unicast(packet->source_ipv4) ||
            !ipv4_unicast(packet->destination_ipv4) ||
            !subnet_host_address(packet->source_ipv4) ||
            !subnet_host_address(packet->destination_ipv4)) {
            increment_saturating(&statistics.spoof_dropped);
            return false;
        }
        return true;
    }

    if (frame->ether_type == ASTEROID_NET_ETHERTYPE_ARP) {
        if (!packet->source_address_valid ||
            !ipv4_unicast(packet->destination_ipv4) ||
            !subnet_host_address(packet->destination_ipv4) ||
            (packet->arp_probe
                ? packet->source_ipv4 != 0U
                : (!ipv4_unicast(packet->source_ipv4) ||
                   !subnet_host_address(packet->source_ipv4)))) {
            increment_saturating(&statistics.spoof_dropped);
            return false;
        }
    }
    return true;
}

static void expire_buckets(uint64_t now) {
    for (uint32_t i = 0; i < RATE_BUCKET_COUNT; ++i) {
        rate_bucket_t *bucket = &buckets[i];
        if (bucket->used && now >= bucket->last_seen &&
            now - bucket->last_seen >= RATE_IDLE_TIMEOUT_TICKS)
            *bucket = (rate_bucket_t){0};
    }
}

bool asteroid_net_guard_rate_limit(
    asteroid_firewall_direction_t direction,
    const asteroid_firewall_packet_info_t *packet) {
    if (direction != ASTEROID_FIREWALL_INGRESS &&
        direction != ASTEROID_FIREWALL_EGRESS) return false;
    /* The legacy Ethernet-only wrapper has no metadata; parsed network paths
       always provide it, including ARP source-address metadata. */
    if (packet == 0) return true;
    if (!packet->ipv4_valid && !packet->source_address_valid) return true;
    /* ARP uses protocol zero; source-zero probes share one bucket. */
    uint8_t protocol = packet->ipv4_valid ? packet->ip_protocol : 0U;

    uint64_t now = packet->now_ticks;
    expire_buckets(now);
    rate_bucket_t *bucket = 0;
    rate_bucket_t *free_bucket = 0;
    for (uint32_t i = 0; i < RATE_BUCKET_COUNT; ++i) {
        rate_bucket_t *candidate = &buckets[i];
        if (!candidate->used) {
            if (free_bucket == 0) free_bucket = candidate;
            continue;
        }
        if (candidate->source_ipv4 == packet->source_ipv4 &&
            candidate->protocol == protocol &&
            candidate->direction == direction) {
            bucket = candidate;
            break;
        }
    }

    if (bucket == 0) {
        if (free_bucket == 0) {
            increment_saturating(&statistics.bucket_exhausted);
            return false;
        }
        bucket = free_bucket;
        *bucket = (rate_bucket_t){
            .used = true,
            .source_ipv4 = packet->source_ipv4,
            .protocol = protocol,
            .direction = direction,
            .tokens = RATE_BURST_TOKENS,
            .last_refill = now,
            .last_seen = now
        };
    } else if (now > bucket->last_refill) {
        uint64_t elapsed = now - bucket->last_refill;
        uint64_t missing = RATE_BURST_TOKENS - bucket->tokens;
        uint64_t ticks_to_full =
            (missing + RATE_REFILL_PER_TICK - 1U) / RATE_REFILL_PER_TICK;
        if (elapsed >= ticks_to_full) {
            bucket->tokens = RATE_BURST_TOKENS;
        } else {
            bucket->tokens = (uint16_t)(bucket->tokens +
                elapsed * RATE_REFILL_PER_TICK);
        }
        bucket->last_refill = now;
    }

    bucket->last_seen = now;
    if (bucket->tokens == 0U) {
        increment_saturating(&statistics.rate_limited);
        return false;
    }
    --bucket->tokens;
    return true;
}

void asteroid_net_guard_get_stats(asteroid_net_guard_stats_t *stats) {
    if (stats == 0) return;
    *stats = statistics;
}
