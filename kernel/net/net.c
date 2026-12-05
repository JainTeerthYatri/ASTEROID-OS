#include <asteroid/net.h>
#include <asteroid/e1000.h>
#include <asteroid/ethernet.h>
#include <asteroid/firewall.h>
#include <asteroid/netbuf.h>

static asteroid_net_stats_t statistics;

static void increment_saturating(uint64_t *value) {
    if (*value != UINT64_MAX) ++*value;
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

        if (!asteroid_firewall_evaluate(ASTEROID_FIREWALL_INGRESS,
                                        &parsed)) {
            increment_saturating(&statistics.firewall_dropped);
            (void)asteroid_netbuf_release(handle);
            continue;
        }

        /* Deliberately do not expose accepted bytes to a caller yet. The
           protocol dispatcher is added with validated ARP/IPv4 handlers. */
        increment_saturating(&statistics.policy_allowed_unhandled);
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
    if (!asteroid_firewall_evaluate(ASTEROID_FIREWALL_EGRESS, &parsed)) {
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
