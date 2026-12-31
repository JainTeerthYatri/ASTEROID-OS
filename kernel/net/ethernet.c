#include <asteroid/ethernet.h>

static uint16_t read_be16(const uint8_t *bytes) {
    return (uint16_t)(((uint16_t)bytes[0] << 8) | bytes[1]);
}

static void copy_bytes(uint8_t *destination, const uint8_t *source,
                       uint32_t length) {
    for (uint32_t i = 0; i < length; ++i) destination[i] = source[i];
}

static bool valid_source_mac(const uint8_t mac[6]) {
    uint8_t any = 0U;
    for (uint32_t i = 0; i < 6U; ++i) any |= mac[i];
    return any != 0U && (mac[0] & 1U) == 0U;
}

static bool valid_destination_mac(const uint8_t mac[6]) {
    uint8_t any = 0U;
    for (uint32_t i = 0; i < 6U; ++i) any |= mac[i];
    return any != 0U;
}

bool asteroid_ethernet_parse(const uint8_t *frame, uint32_t length,
                             asteroid_ethernet_frame_t *parsed) {
    if (frame == 0 || parsed == 0 ||
        length < ASTEROID_NET_ETHERNET_HEADER_SIZE ||
        length > ASTEROID_NET_FRAME_MAX) return false;

    if (!valid_destination_mac(frame) ||
        !valid_source_mac(frame + 6U)) return false;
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
        /* VID 4095 is reserved and must not enter policy evaluation. */
        if (parsed->vlan_id == 0x0FFFU) return false;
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
