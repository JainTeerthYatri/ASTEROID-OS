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
#include <asteroid/timer.h>
#include <asteroid/net_guard.h>

static asteroid_net_stats_t statistics;

static void increment_saturating(uint64_t *value) {
    if (*value != UINT64_MAX) ++*value;
}

static uint32_t ipv4_to_u32(const uint8_t address[4]) {
    return ((uint32_t)address[0] << 24) |
           ((uint32_t)address[1] << 16) |
           ((uint32_t)address[2] << 8) |
           (uint32_t)address[3];
}

static bool validate_network_payload(const uint8_t *frame,
                                     const asteroid_ethernet_frame_t *parsed,
                                     asteroid_net_stats_t *stats,
                                     asteroid_firewall_packet_info_t *info) {
    if (info == 0) return false;
    *info = (asteroid_firewall_packet_info_t){0};
    info->now_ticks = asteroid_timer_ticks();
    if (parsed->ether_type == ASTEROID_NET_ETHERTYPE_ARP) {
        asteroid_arp_packet_t arp;
        if (!asteroid_arp_parse(frame + parsed->payload_offset,
                parsed->payload_length, parsed->source, &arp)) {
            increment_saturating(&stats->malformed_network);
            return false;
        }
        info->source_address_valid = true;
        info->source_ipv4 = ipv4_to_u32(arp.sender_protocol);
        info->destination_ipv4 = ipv4_to_u32(arp.target_protocol);
        info->arp_probe = arp.operation == 1U && info->source_ipv4 == 0U;
        increment_saturating(&stats->arp_valid);
    } else if (parsed->ether_type == ASTEROID_NET_ETHERTYPE_IPV4) {
        asteroid_ipv4_packet_t ipv4;
        if (!asteroid_ipv4_parse(frame + parsed->payload_offset,
                parsed->payload_length, &ipv4)) {
            increment_saturating(&stats->malformed_network);
            return false;
        }
        increment_saturating(&stats->ipv4_valid);
        info->ipv4_valid = true;
        info->source_address_valid = true;
        info->source_ipv4 = ipv4_to_u32(ipv4.source);
        info->destination_ipv4 = ipv4_to_u32(ipv4.destination);
        info->ip_protocol = ipv4.protocol;
        const uint8_t *transport = frame + parsed->payload_offset + 20U;
        uint32_t transport_length = (uint32_t)ipv4.total_length - 20U;
        if (ipv4.protocol == 17U) {
            asteroid_udp_packet_t udp;
            if (!asteroid_udp_parse(transport, transport_length, &ipv4, &udp)) {
                increment_saturating(&stats->malformed_transport);
                return false;
            }
            increment_saturating(&stats->udp_valid);
            info->ports_valid = true;
            info->source_port = udp.source_port;
            info->destination_port = udp.destination_port;
        } else if (ipv4.protocol == 1U) {
            asteroid_icmp_echo_t icmp;
            if (!asteroid_icmp_parse_echo(transport, transport_length,
                                          &ipv4, &icmp)) {
                increment_saturating(&stats->malformed_transport);
                return false;
            }
            increment_saturating(&stats->icmp_echo_valid);
        } else if (ipv4.protocol == 6U) {
            asteroid_tcp_packet_t tcp;
            if (!asteroid_tcp_parse(transport, transport_length,
                                    &ipv4, &tcp)) {
                increment_saturating(&stats->malformed_transport);
                return false;
            }
            increment_saturating(&stats->tcp_valid);
            info->ports_valid = true;
            info->source_port = tcp.source_port;
            info->destination_port = tcp.destination_port;
            info->tcp_flags = tcp.flags;
            info->tcp_sequence = tcp.sequence;
            info->tcp_acknowledgement = tcp.acknowledgement;
        } else {
            increment_saturating(&stats->policy_allowed_unhandled);
        }
    } else {
        increment_saturating(&stats->policy_allowed_unhandled);
    }
    return true;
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
        uint32_t capacity = 0U;
        uint32_t length = 0U;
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

        asteroid_firewall_packet_info_t packet_info;
        if (!validate_network_payload(frame, &parsed, &statistics,
                                      &packet_info)) {
            (void)asteroid_netbuf_release(handle);
            continue;
        }
        if (!asteroid_net_guard_validate(&parsed, &packet_info)) {
            increment_saturating(&statistics.spoof_dropped);
            (void)asteroid_netbuf_release(handle);
            continue;
        }
        if (!asteroid_firewall_evaluate_packet(ASTEROID_FIREWALL_INGRESS,
                                               &parsed, &packet_info)) {
            increment_saturating(&statistics.firewall_dropped);
            (void)asteroid_netbuf_release(handle);
            continue;
        }

        /* Policy-approved packets are validated but not dispatched until
           ARP cache, routing, and endpoint delivery are implemented. */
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
    asteroid_firewall_packet_info_t packet_info;
    if (!validate_network_payload(frame, &parsed, &statistics, &packet_info)) {
        increment_saturating(&statistics.transmit_dropped);
        return -1;
    }
    if (!asteroid_net_guard_validate(&parsed, &packet_info)) {
        increment_saturating(&statistics.spoof_dropped);
        increment_saturating(&statistics.transmit_dropped);
        return -1;
    }
    if (!asteroid_firewall_evaluate_packet(ASTEROID_FIREWALL_EGRESS,
                                           &parsed, &packet_info)) {
        increment_saturating(&statistics.transmit_dropped);
        return -1;
    }
    if (!asteroid_e1000_transmit(frame, length)) {
        increment_saturating(&statistics.transmit_errors);
        return -1;
    }
    increment_saturating(&statistics.transmitted);
    return 0;
}

void asteroid_net_get_stats(asteroid_net_stats_t *stats) {
    if (stats == 0) return;
    *stats = statistics;
}
