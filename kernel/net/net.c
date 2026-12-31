#include <asteroid/net.h>
#include <asteroid/e1000.h>
#include <asteroid/ethernet.h>
#include <asteroid/firewall.h>
#include <asteroid/netbuf.h>
#include <asteroid/arp.h>
#include <asteroid/ipv4.h>
#include <asteroid/udp.h>
#include <asteroid/icmp.h>
#include <asteroid/tcp.h>
#include <asteroid/tcp_stack.h>
#include <asteroid/timer.h>
#include <asteroid/net_guard.h>

#define ARP_CACHE_CAPACITY 16U
#define ARP_CACHE_TTL_TICKS 3000U
#define ARP_PENDING_CAPACITY 16U
#define ARP_PENDING_TTL_TICKS 500U
#define IPV4_HEADER_SIZE 20U
#define UDP_HEADER_SIZE 8U

typedef struct {
    bool valid;
    uint32_t address;
    uint8_t mac[6];
    uint64_t expires;
} arp_cache_entry_t;

typedef struct {
    bool valid;
    uint32_t address;
    uint64_t expires;
} arp_pending_entry_t;

static asteroid_net_stats_t statistics;
static arp_cache_entry_t arp_cache[ARP_CACHE_CAPACITY];
static arp_pending_entry_t arp_pending[ARP_PENDING_CAPACITY];
static uint8_t local_mac[6];
static uint8_t local_ipv4[4];
static uint8_t local_netmask[4];
static bool network_configured;
static uint16_t next_ipv4_id = 1U;

static uint64_t deadline(uint64_t now, uint64_t timeout) {
    return now > UINT64_MAX - timeout ? UINT64_MAX : now + timeout;
}

static void increment_saturating(uint64_t *value) {
    if (*value != UINT64_MAX) ++*value;
}

static void write_be16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static uint32_t ipv4_to_u32(const uint8_t address[4]) {
    return ((uint32_t)address[0] << 24) |
           ((uint32_t)address[1] << 16) |
           ((uint32_t)address[2] << 8) | (uint32_t)address[3];
}

static bool mac_is_unicast(const uint8_t mac[6]) {
    uint8_t any = 0U;
    for (uint32_t i = 0; i < 6U; ++i) any |= mac[i];
    return any != 0U && (mac[0] & 1U) == 0U;
}

static bool ipv4_equal(const uint8_t a[4], const uint8_t b[4]) {
    uint8_t difference = 0U;
    for (uint32_t i = 0; i < 4U; ++i) difference |= (uint8_t)(a[i] ^ b[i]);
    return difference == 0U;
}

static uint16_t checksum(const uint8_t *data, uint32_t length) {
    uint32_t sum = 0U;
    uint32_t i = 0U;
    for (; i + 1U < length; i += 2U) {
        sum += ((uint32_t)data[i] << 8) | data[i + 1U];
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }
    if (i < length) sum += (uint32_t)data[i] << 8;
    sum = (sum & 0xFFFFU) + (sum >> 16);
    sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)~sum;
}

static void expire_pending_arp(uint64_t now) {
    for (uint32_t i = 0; i < ARP_PENDING_CAPACITY; ++i)
        if (arp_pending[i].valid && arp_pending[i].expires <= now)
            arp_pending[i] = (arp_pending_entry_t){0};
}

static bool pending_arp_record(uint32_t address) {
    uint64_t now = asteroid_timer_ticks();
    expire_pending_arp(now);
    uint32_t free_slot = ARP_PENDING_CAPACITY;
    for (uint32_t i = 0; i < ARP_PENDING_CAPACITY; ++i) {
        if (arp_pending[i].valid && arp_pending[i].address == address) {
            arp_pending[i].expires = deadline(now, ARP_PENDING_TTL_TICKS);
            return true;
        }
        if (!arp_pending[i].valid && free_slot == ARP_PENDING_CAPACITY)
            free_slot = i;
    }
    if (free_slot == ARP_PENDING_CAPACITY) return false;
    arp_pending[free_slot] = (arp_pending_entry_t){
        .valid = true, .address = address,
        .expires = deadline(now, ARP_PENDING_TTL_TICKS)
    };
    return true;
}

static void pending_arp_remove(uint32_t address) {
    for (uint32_t i = 0; i < ARP_PENDING_CAPACITY; ++i)
        if (arp_pending[i].valid && arp_pending[i].address == address)
            arp_pending[i] = (arp_pending_entry_t){0};
}

static bool pending_arp_consume(uint32_t address) {
    uint64_t now = asteroid_timer_ticks();
    expire_pending_arp(now);
    for (uint32_t i = 0; i < ARP_PENDING_CAPACITY; ++i) {
        if (arp_pending[i].valid && arp_pending[i].address == address) {
            arp_pending[i] = (arp_pending_entry_t){0};
            return true;
        }
    }
    return false;
}

static bool mac_equal(const uint8_t a[6], const uint8_t b[6]) {
    uint8_t difference = 0U;
    for (uint32_t i = 0; i < 6U; ++i)
        difference |= (uint8_t)(a[i] ^ b[i]);
    return difference == 0U;
}

static bool cache_observe_arp_request(const asteroid_arp_packet_t *request) {
    if (request == 0 || request->operation != 1U) return false;
    uint32_t ip = ipv4_to_u32(request->sender_protocol);
    if (ip == 0U) return true; /* ARP probe has no sender mapping to learn. */
    uint64_t now = asteroid_timer_ticks();
    for (uint32_t i = 0; i < ARP_CACHE_CAPACITY; ++i) {
        if (!arp_cache[i].valid || arp_cache[i].address != ip ||
            arp_cache[i].expires <= now) continue;
        if (!mac_equal(arp_cache[i].mac, request->sender_hardware)) {
            increment_saturating(&statistics.arp_conflicts);
            return false;
        }
    }
    /* Requests are not trusted as evidence for populating the ARP cache. */
    return true;
}

static bool cache_update_from_arp_reply(const asteroid_arp_packet_t *reply) {
    if (reply == 0 || reply->operation != 2U ||
        !ipv4_equal(reply->target_protocol, local_ipv4) ||
        !mac_equal(reply->target_hardware, local_mac)) return false;
    uint32_t ip = ipv4_to_u32(reply->sender_protocol);
    if (ip == 0U || !mac_is_unicast(reply->sender_hardware)) return false;
    uint32_t slot = ARP_CACHE_CAPACITY;
    uint64_t now = asteroid_timer_ticks();
    for (uint32_t i = 0; i < ARP_CACHE_CAPACITY; ++i) {
        if (arp_cache[i].valid && arp_cache[i].address == ip) {
            if (arp_cache[i].expires > now &&
                !mac_equal(arp_cache[i].mac, reply->sender_hardware)) {
                increment_saturating(&statistics.arp_conflicts);
                return false;
            }
            slot = i;
            break;
        }
        if (slot == ARP_CACHE_CAPACITY &&
            (!arp_cache[i].valid || arp_cache[i].expires <= now)) slot = i;
    }
    if (slot == ARP_CACHE_CAPACITY) return false;
    if (!pending_arp_consume(ip)) {
        increment_saturating(&statistics.arp_unsolicited);
        return false;
    }
    arp_cache[slot].valid = true;
    arp_cache[slot].address = ip;
    for (uint32_t i = 0; i < 6U; ++i)
        arp_cache[slot].mac[i] = reply->sender_hardware[i];
    arp_cache[slot].expires = deadline(now, ARP_CACHE_TTL_TICKS);
    return true;
}
bool asteroid_net_arp_lookup(const uint8_t address[4], uint8_t mac[6]) {
    if (address == 0 || mac == 0) return false;
    uint32_t ip = ipv4_to_u32(address);
    uint64_t now = asteroid_timer_ticks();
    for (uint32_t i = 0; i < ARP_CACHE_CAPACITY; ++i) {
        if (arp_cache[i].valid && arp_cache[i].expires <= now)
            arp_cache[i].valid = false;
        if (arp_cache[i].valid && arp_cache[i].address == ip) {
            for (uint32_t j = 0; j < 6U; ++j) mac[j] = arp_cache[i].mac[j];
            return true;
        }
    }
    return false;
}

void asteroid_net_arp_cache_flush(void) {
    for (uint32_t i = 0; i < ARP_CACHE_CAPACITY; ++i)
        arp_cache[i] = (arp_cache_entry_t){0};
    for (uint32_t i = 0; i < ARP_PENDING_CAPACITY; ++i)
        arp_pending[i] = (arp_pending_entry_t){0};
}

bool asteroid_net_init(const uint8_t mac[6], const uint8_t ipv4[4],
                       const uint8_t netmask[4]) {
    if (mac == 0 || ipv4 == 0 || netmask == 0 ||
        !mac_is_unicast(mac) || ipv4_to_u32(ipv4) == 0U) return false;
    bool saw_zero = false;
    for (uint32_t i = 0; i < 4U; ++i) {
        for (uint32_t bit = 0; bit < 8U; ++bit) {
            bool one = (netmask[i] & (uint8_t)(0x80U >> bit)) != 0U;
            if (!one) saw_zero = true;
            else if (saw_zero) return false;
        }
    }
    if (!asteroid_net_guard_configure_ipv4(ipv4, netmask)) return false;
    for (uint32_t i = 0; i < 4U; ++i) {
        local_ipv4[i] = ipv4[i];
        local_netmask[i] = netmask[i];
    }
    for (uint32_t i = 0; i < 6U; ++i) local_mac[i] = mac[i];
    for (uint32_t i = 0; i < ARP_CACHE_CAPACITY; ++i)
        arp_cache[i] = (arp_cache_entry_t){0};
    for (uint32_t i = 0; i < ARP_PENDING_CAPACITY; ++i)
        arp_pending[i] = (arp_pending_entry_t){0};
    network_configured = true;
    return true;
}

bool asteroid_net_get_ipv4(uint8_t ipv4[4], uint8_t netmask[4]) {
    if (!network_configured || ipv4 == 0 || netmask == 0) return false;
    for (uint32_t i = 0; i < 4U; ++i) {
        ipv4[i] = local_ipv4[i];
        netmask[i] = local_netmask[i];
    }
    return true;
}

static bool send_arp_reply(const asteroid_arp_packet_t *request) {
    uint8_t frame[42] = {0};
    for (uint32_t i = 0; i < 6U; ++i) {
        frame[i] = request->sender_hardware[i];
        frame[6U + i] = local_mac[i];
    }
    write_be16(frame + 12U, ASTEROID_NET_ETHERTYPE_ARP);
    uint8_t *arp = frame + 14U;
    write_be16(arp, 1U);
    write_be16(arp + 2U, 0x0800U);
    arp[4] = 6U; arp[5] = 4U;
    write_be16(arp + 6U, 2U);
    for (uint32_t i = 0; i < 6U; ++i) {
        arp[8U + i] = local_mac[i];
        arp[18U + i] = request->sender_hardware[i];
    }
    for (uint32_t i = 0; i < 4U; ++i) {
        arp[14U + i] = local_ipv4[i];
        arp[24U + i] = request->sender_protocol[i];
    }
    return asteroid_net_send(frame, sizeof(frame)) == 0;
}

static bool send_ipv4_packet(const uint8_t destination_mac[6],
                             const uint8_t destination_ip[4],
                             uint8_t protocol, const uint8_t *payload,
                             uint32_t payload_length) {
    if ((payload_length != 0U && payload == 0) ||
        payload_length > ASTEROID_NET_FRAME_MAX -
        14U - IPV4_HEADER_SIZE) return false;
    uint32_t total = IPV4_HEADER_SIZE + payload_length;
    uint8_t frame[ASTEROID_NET_FRAME_MAX] = {0};
    for (uint32_t i = 0; i < 6U; ++i) {
        frame[i] = destination_mac[i];
        frame[6U + i] = local_mac[i];
    }
    write_be16(frame + 12U, ASTEROID_NET_ETHERTYPE_IPV4);
    uint8_t *ip = frame + 14U;
    ip[0] = 0x45U;
    write_be16(ip + 2U, (uint16_t)total);
    write_be16(ip + 4U, next_ipv4_id++);
    write_be16(ip + 6U, 0x4000U);
    ip[8] = 64U;
    ip[9] = protocol;
    for (uint32_t i = 0; i < 4U; ++i) {
        ip[12U + i] = local_ipv4[i];
        ip[16U + i] = destination_ip[i];
    }
    write_be16(ip + 10U, checksum(ip, IPV4_HEADER_SIZE));
    for (uint32_t i = 0; i < payload_length; ++i)
        ip[IPV4_HEADER_SIZE + i] = payload[i];
    return asteroid_net_send(frame, 14U + total) == 0;
}

static bool dispatch_icmp(const uint8_t *payload, uint32_t length,
                          const asteroid_ipv4_packet_t *ip,
                          const uint8_t source_mac[6]) {
    asteroid_icmp_echo_t echo;
    if (!asteroid_icmp_parse_echo(payload, length, ip, &echo) ||
        echo.type != 8U || echo.code != 0U) return false;
    uint8_t reply[ASTEROID_NET_FRAME_MAX - 14U - IPV4_HEADER_SIZE];
    if (length > sizeof(reply)) return false;
    for (uint32_t i = 0; i < length; ++i) reply[i] = payload[i];
    reply[0] = 0U;
    reply[2] = 0U; reply[3] = 0U;
    write_be16(reply + 2U, checksum(reply, length));
    bool sent = send_ipv4_packet(source_mac, ip->source, 1U, reply, length);
    if (sent) increment_saturating(&statistics.icmp_echo_replies);
    return sent;
}

static bool dispatch_ipv4(const uint8_t *frame,
                          const asteroid_ethernet_frame_t *ethernet) {
    if (!network_configured) return false;
    const uint8_t *ip_bytes = frame + ethernet->payload_offset;
    asteroid_ipv4_packet_t ip;
    if (!asteroid_ipv4_parse(ip_bytes, ethernet->payload_length, &ip))
        return false;
    if (!ipv4_equal(ip.destination, local_ipv4)) {
        increment_saturating(&statistics.nonlocal_dropped);
        return false;
    }
    const uint8_t *transport = ip_bytes + IPV4_HEADER_SIZE;
    uint32_t transport_length = (uint32_t)ip.total_length - IPV4_HEADER_SIZE;
    if (ip.protocol == 1U)
        return dispatch_icmp(transport, transport_length, &ip, ethernet->source);
    if (ip.protocol == 17U) {
        asteroid_udp_packet_t udp;
        if (!asteroid_udp_parse(transport, transport_length, &ip, &udp))
            return false;
        if (!asteroid_udp_deliver(ip.source, udp.source_port,
                udp.destination_port, transport + UDP_HEADER_SIZE,
                (uint32_t)udp.length - UDP_HEADER_SIZE)) {
            increment_saturating(&statistics.udp_endpoint_dropped);
            return false;
        }
        increment_saturating(&statistics.udp_delivered);
        return true;
    }
    if (ip.protocol == 6U) {
        asteroid_tcp_packet_t tcp;
        if (!asteroid_tcp_parse(transport, transport_length, &ip, &tcp))
            return false;
        asteroid_tcp_stack_input(&ip, ethernet->source, &tcp,
                                 transport + tcp.header_length);
        return true;
    }
    return false;
}

static uint32_t checksum_add_bytes(uint32_t sum, const uint8_t *data,
                                   uint32_t length) {
    uint32_t i = 0U;
    for (; i + 1U < length; i += 2U) {
        sum += ((uint32_t)data[i] << 8) | data[i + 1U];
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }
    if (i < length) sum += (uint32_t)data[i] << 8;
    return (sum & 0xFFFFU) + (sum >> 16);
}

static bool send_arp_request(const uint8_t destination_ip[4]) {
    uint32_t address = ipv4_to_u32(destination_ip);
    if (!pending_arp_record(address)) return false;
    uint8_t frame[42] = {0};
    for (uint32_t i = 0; i < 6U; ++i) {
        frame[i] = 0xFFU;
        frame[6U+i] = local_mac[i];
    }
    write_be16(frame + 12U, ASTEROID_NET_ETHERTYPE_ARP);
    uint8_t *arp = frame + 14U;
    write_be16(arp, 1U);
    write_be16(arp + 2U, 0x0800U);
    arp[4] = 6U; arp[5] = 4U;
    write_be16(arp + 6U, 1U);
    for (uint32_t i = 0; i < 6U; ++i) arp[8U+i] = local_mac[i];
    for (uint32_t i = 0; i < 4U; ++i) {
        arp[14U+i] = local_ipv4[i];
        arp[24U+i] = destination_ip[i];
    }
    if (asteroid_net_send(frame, sizeof(frame)) == 0) return true;
    pending_arp_remove(address);
    return false;
}
int32_t asteroid_net_udp_send(uint16_t source_port, uint32_t destination_ipv4,
                              uint16_t destination_port,
                              const uint8_t *payload, uint32_t payload_length) {
    if (!network_configured || source_port == 0U || destination_port == 0U ||
        destination_ipv4 == 0U ||
        (payload_length != 0U && payload == 0) ||
        payload_length > ASTEROID_NET_FRAME_MAX - 14U - IPV4_HEADER_SIZE - UDP_HEADER_SIZE)
        return -22;
    uint8_t destination_ip[4] = {
        (uint8_t)(destination_ipv4 >> 24), (uint8_t)(destination_ipv4 >> 16),
        (uint8_t)(destination_ipv4 >> 8), (uint8_t)destination_ipv4
    };
    for (uint32_t i = 0; i < 4U; ++i)
        if ((destination_ip[i] & local_netmask[i]) !=
            (local_ipv4[i] & local_netmask[i])) return -101;
    uint8_t destination_mac[6];
    if (!asteroid_net_arp_lookup(destination_ip, destination_mac)) {
        return send_arp_request(destination_ip) ? -11 : -13;
    }
    uint16_t udp_length = (uint16_t)(UDP_HEADER_SIZE + payload_length);
    uint8_t segment[ASTEROID_NET_FRAME_MAX - 14U - IPV4_HEADER_SIZE];
    write_be16(segment, source_port);
    write_be16(segment + 2U, destination_port);
    write_be16(segment + 4U, udp_length);
    segment[6] = 0U; segment[7] = 0U;
    for (uint32_t i = 0; i < payload_length; ++i)
        segment[UDP_HEADER_SIZE+i] = payload[i];
    uint32_t sum = 0U;
    sum = checksum_add_bytes(sum, local_ipv4, 4U);
    sum = checksum_add_bytes(sum, destination_ip, 4U);
    sum += 17U + udp_length;
    sum = checksum_add_bytes(sum, segment, udp_length);
    sum = (sum & 0xFFFFU) + (sum >> 16);
    sum = (sum & 0xFFFFU) + (sum >> 16);
    uint16_t udp_checksum = (uint16_t)~sum;
    if (udp_checksum == 0U) udp_checksum = 0xFFFFU;
    write_be16(segment + 6U, udp_checksum);
    return send_ipv4_packet(destination_mac, destination_ip, 17U,
                            segment, udp_length) ? 0 : -13;
}

int32_t asteroid_net_send_ipv4(const uint8_t destination_mac[6],
                                const uint8_t destination_ip[4],
                                uint8_t protocol, const uint8_t *payload,
                                uint32_t payload_length) {
    if (destination_mac == 0 || destination_ip == 0 ||
        (payload_length != 0U && payload == 0)) return -22;
    return send_ipv4_packet(destination_mac, destination_ip, protocol,
                            payload, payload_length) ? 0 : -13;
}

int32_t asteroid_net_arp_request(uint32_t destination_ipv4) {
    if (!network_configured || destination_ipv4 == 0U) return -19;
    uint8_t address[4] = {
        (uint8_t)(destination_ipv4 >> 24), (uint8_t)(destination_ipv4 >> 16),
        (uint8_t)(destination_ipv4 >> 8), (uint8_t)destination_ipv4
    };
    for (uint32_t i = 0; i < 4U; ++i)
        if ((address[i] & local_netmask[i]) !=
            (local_ipv4[i] & local_netmask[i])) return -101;
    uint8_t mac[6];
    if (asteroid_net_arp_lookup(address, mac)) return 0;
    return send_arp_request(address) ? 0 : -13;
}

uint32_t asteroid_net_poll(void) {
    uint32_t processed = 0U;
    for (uint32_t budget = 0; budget < ASTEROID_NET_POLL_BUDGET; ++budget) {
        asteroid_netbuf_handle_t handle;
        if (!asteroid_netbuf_acquire(&handle)) {
            increment_saturating(&statistics.buffer_exhausted);
            break;
        }
        uint8_t *frame = 0;
        uint32_t capacity = 0U, length = 0U;
        if (!asteroid_netbuf_data(handle, &frame, &capacity)) {
            (void)asteroid_netbuf_release(handle);
            increment_saturating(&statistics.buffer_exhausted);
            break;
        }
        if (!asteroid_e1000_receive(frame, capacity, &length)) {
            (void)asteroid_netbuf_release(handle);
            break;
        }
        ++processed;
        increment_saturating(&statistics.received);
        asteroid_ethernet_frame_t parsed;
        if (!asteroid_ethernet_parse(frame, length, &parsed)) {
            increment_saturating(&statistics.malformed);
            (void)asteroid_netbuf_release(handle);
            continue;
        }
        asteroid_firewall_packet_info_t info = {0};
        info.now_ticks = asteroid_timer_ticks();
        bool valid = true;
        asteroid_arp_packet_t arp;
        asteroid_ipv4_packet_t ipv4;
        if (parsed.ether_type == ASTEROID_NET_ETHERTYPE_ARP) {
            valid = asteroid_arp_parse(frame + parsed.payload_offset,
                parsed.payload_length, parsed.source, &arp);
            if (valid) {
                info.source_address_valid = true;
                info.source_ipv4 = ipv4_to_u32(arp.sender_protocol);
                info.destination_ipv4 = ipv4_to_u32(arp.target_protocol);
                info.arp_probe = arp.operation == 1U && info.source_ipv4 == 0U;
                increment_saturating(&statistics.arp_valid);
            }
        } else if (parsed.ether_type == ASTEROID_NET_ETHERTYPE_IPV4) {
            valid = asteroid_ipv4_parse(frame + parsed.payload_offset,
                parsed.payload_length, &ipv4);
            if (valid) {
                info.ipv4_valid = true;
                info.source_address_valid = true;
                info.source_ipv4 = ipv4_to_u32(ipv4.source);
                info.destination_ipv4 = ipv4_to_u32(ipv4.destination);
                info.ip_protocol = ipv4.protocol;
                const uint8_t *transport = frame + parsed.payload_offset + IPV4_HEADER_SIZE;
                uint32_t tlen = (uint32_t)ipv4.total_length - IPV4_HEADER_SIZE;
                if (ipv4.protocol == 17U) {
                    asteroid_udp_packet_t udp;
                    valid = asteroid_udp_parse(transport, tlen, &ipv4, &udp);
                    if (valid) {
                        info.ports_valid = true;
                    } else {
                        increment_saturating(&statistics.malformed_transport);
                    }
                    if (valid) {
                        info.source_port = udp.source_port;
                        info.destination_port = udp.destination_port;
                        increment_saturating(&statistics.udp_valid);
                    }
                } else if (ipv4.protocol == 1U) {
                    asteroid_icmp_echo_t icmp;
                    valid = asteroid_icmp_parse_echo(transport, tlen, &ipv4, &icmp);
                    if (valid) increment_saturating(&statistics.icmp_echo_valid);
                    else increment_saturating(&statistics.malformed_transport);
                } else if (ipv4.protocol == 6U) {
                    asteroid_tcp_packet_t tcp;
                    valid = asteroid_tcp_parse(transport, tlen, &ipv4, &tcp);
                    if (valid) {
                        info.ports_valid = true;
                        info.source_port = tcp.source_port;
                        info.destination_port = tcp.destination_port;
                        info.tcp_flags = tcp.flags;
                        info.tcp_sequence = tcp.sequence;
                        info.tcp_acknowledgement = tcp.acknowledgement;
                        info.tcp_payload_length = tcp.payload_length;
                        info.tcp_window = tcp.window;
                        increment_saturating(&statistics.tcp_valid);
                    } else {
                        increment_saturating(&statistics.malformed_transport);
                    }
                }
                if (valid) increment_saturating(&statistics.ipv4_valid);
            }
        }
        if (!valid) {
            increment_saturating(&statistics.malformed_network);
            (void)asteroid_netbuf_release(handle);
            continue;
        }
        if (!asteroid_net_guard_validate(&parsed, &info)) {
            increment_saturating(&statistics.spoof_dropped);
            (void)asteroid_netbuf_release(handle);
            continue;
        }
        if (!asteroid_firewall_evaluate_packet(ASTEROID_FIREWALL_INGRESS,
                                               &parsed, &info)) {
            increment_saturating(&statistics.firewall_dropped);
            (void)asteroid_netbuf_release(handle);
            continue;
        }
        bool dispatched = false;
        if (parsed.ether_type == ASTEROID_NET_ETHERTYPE_ARP) {
            if (arp.operation == 2U) {
                dispatched = cache_update_from_arp_reply(&arp);
            } else if (arp.operation == 1U) {
                if (!cache_observe_arp_request(&arp)) {
                    dispatched = false;
                } else if (network_configured &&
                    ipv4_equal(arp.target_protocol, local_ipv4)) {
                    dispatched = send_arp_reply(&arp);
                } else {
                    dispatched = true;
                }
            }
        } else if (parsed.ether_type == ASTEROID_NET_ETHERTYPE_IPV4) {
            dispatched = dispatch_ipv4(frame, &parsed);
        }
        if (!dispatched) increment_saturating(&statistics.policy_allowed_unhandled);
        (void)asteroid_netbuf_release(handle);
    }
    return processed;
}

int asteroid_net_send(const uint8_t *frame, uint32_t length) {
    if (frame == 0 || length < ASTEROID_NET_ETHERNET_HEADER_SIZE ||
        length > ASTEROID_NET_FRAME_MAX) {
        increment_saturating(&statistics.transmit_dropped);
        return -1;
    }
    asteroid_ethernet_frame_t parsed;
    if (!asteroid_ethernet_parse(frame, length, &parsed)) {
        increment_saturating(&statistics.transmit_dropped);
        return -1;
    }
    asteroid_firewall_packet_info_t info = {0};
    info.now_ticks = asteroid_timer_ticks();
    if (parsed.ether_type == ASTEROID_NET_ETHERTYPE_ARP) {
        asteroid_arp_packet_t arp;
        if (!asteroid_arp_parse(frame + parsed.payload_offset,
                parsed.payload_length, parsed.source, &arp)) {
            increment_saturating(&statistics.malformed_network);
            increment_saturating(&statistics.transmit_dropped);
            return -1;
        }
        increment_saturating(&statistics.arp_valid);
        info.source_address_valid = true;
        info.source_ipv4 = ipv4_to_u32(arp.sender_protocol);
        info.destination_ipv4 = ipv4_to_u32(arp.target_protocol);
        info.arp_probe = arp.operation == 1U && info.source_ipv4 == 0U;
    } else if (parsed.ether_type == ASTEROID_NET_ETHERTYPE_IPV4) {
        asteroid_ipv4_packet_t ip;
        if (!asteroid_ipv4_parse(frame + parsed.payload_offset,
                parsed.payload_length, &ip)) {
            increment_saturating(&statistics.malformed_network);
            increment_saturating(&statistics.transmit_dropped);
            return -1;
        }
        info.ipv4_valid = true;
        info.source_address_valid = true;
        info.source_ipv4 = ipv4_to_u32(ip.source);
        info.destination_ipv4 = ipv4_to_u32(ip.destination);
        info.ip_protocol = ip.protocol;
        const uint8_t *transport = frame + parsed.payload_offset + IPV4_HEADER_SIZE;
        uint32_t tlen = (uint32_t)ip.total_length - IPV4_HEADER_SIZE;
        if (ip.protocol == 17U) {
            asteroid_udp_packet_t udp;
            if (!asteroid_udp_parse(transport, tlen, &ip, &udp)) {
                increment_saturating(&statistics.malformed_transport);
                goto drop;
            }
            increment_saturating(&statistics.udp_valid);
            info.ports_valid = true;
            info.source_port = udp.source_port;
            info.destination_port = udp.destination_port;
        } else if (ip.protocol == 1U) {
            asteroid_icmp_echo_t icmp;
            if (!asteroid_icmp_parse_echo(transport, tlen, &ip, &icmp)) {
                increment_saturating(&statistics.malformed_transport);
                goto drop;
            }
            increment_saturating(&statistics.icmp_echo_valid);
        } else if (ip.protocol == 6U) {
            asteroid_tcp_packet_t tcp;
            if (!asteroid_tcp_parse(transport, tlen, &ip, &tcp)) {
                increment_saturating(&statistics.malformed_transport);
                goto drop;
            }
            increment_saturating(&statistics.tcp_valid);
            info.ports_valid = true;
            info.source_port = tcp.source_port;
            info.destination_port = tcp.destination_port;
            info.tcp_flags = tcp.flags;
            info.tcp_sequence = tcp.sequence;
            info.tcp_acknowledgement = tcp.acknowledgement;
            info.tcp_payload_length = tcp.payload_length;
            info.tcp_window = tcp.window;
        }
        increment_saturating(&statistics.ipv4_valid);
    }
    if (!asteroid_net_guard_validate(&parsed, &info) ||
        !asteroid_firewall_evaluate_packet(ASTEROID_FIREWALL_EGRESS,
                                            &parsed, &info)) goto drop;
    if (!asteroid_e1000_transmit(frame, length)) {
        increment_saturating(&statistics.transmit_errors);
        return -1;
    }
    increment_saturating(&statistics.transmitted);
    return 0;
drop:
    increment_saturating(&statistics.transmit_dropped);
    return -1;
}

void asteroid_net_get_stats(asteroid_net_stats_t *stats) {
    if (stats != 0) *stats = statistics;
}
