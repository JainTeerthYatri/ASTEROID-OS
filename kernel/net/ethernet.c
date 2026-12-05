#include <asteroid/ethernet.h>

static uint16_t read_be16(const uint8_t *bytes) {
    return (uint16_t)(((uint16_t)bytes[0] << 8) | bytes[1]);
}

static void copy_bytes(uint8_t *destination, const uint8_t *source,
                       uint32_t length) {
    for (uint32_t i = 0; i < length; ++i) destination[i] = source[i];
}

bool asteroid_ethernet_parse(const uint8_t *frame, uint32_t length,
                             asteroid_ethernet_frame_t *parsed) {
    if (frame == 0 || parsed == 0 ||
        length < ASTEROID_NET_ETHERNET_HEADER_SIZE ||
        length > ASTEROID_NET_FRAME_MAX) return false;

    copy_bytes(parsed->destination, frame, 6U);
    copy_bytes(parsed->source, frame + 6U, 6U);
    parsed->vlan_id = 0U;
    parsed->tagged = false;

    uint16_t ether_type = read_be16(frame + 12U);
    uint32_t offset = ASTEROID_NET_ETHERNET_HEADER_SIZE;
    if (ether_type == ASTEROID_NET_ETHERTYPE_VLAN) {
        if (length < ASTEROID_NET_VLAN_HEADER_SIZE) return false;
        uint16_t tag = read_be16(frame + 14U);
        parsed->vlan_id = (uint16_t)(tag & 0x0FFFU);
        ether_type = read_be16(frame + 16U);
        offset = ASTEROID_NET_VLAN_HEADER_SIZE;
        parsed->tagged = true;
        if (ether_type == ASTEROID_NET_ETHERTYPE_VLAN ||
            ether_type == ASTEROID_NET_ETHERTYPE_QINQ) return false;
    } else if (ether_type == ASTEROID_NET_ETHERTYPE_QINQ) {
        return false;
    }

    /* Ethernet II type values are >= 0x0600. 802.3 length frames are not
       accepted until a bounded LLC/SNAP parser is implemented. */
    if (ether_type < 0x0600U || offset > length) return false;

    parsed->ether_type = ether_type;
    parsed->payload_offset = offset;
    parsed->payload_length = length - offset;
    return true;
}
