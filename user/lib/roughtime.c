#include <asteroid/roughtime.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/sha.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define RT_TAG_VER  0x00524556U
#define RT_TAG_SRV  0x00565253U
#define RT_TAG_NONC 0x434E4F4EU
#define RT_TAG_TYPE 0x45505954U
#define RT_TAG_ZZZZ 0x5A5A5A5AU
#define RT_TAG_SIG  0x00474953U
#define RT_TAG_PATH 0x48544150U
#define RT_TAG_SREP 0x50455253U
#define RT_TAG_CERT 0x54524543U
#define RT_TAG_INDX 0x58444E49U
#define RT_TAG_RADI 0x49444152U
#define RT_TAG_MIDP 0x5044494DU
#define RT_TAG_VERS 0x53524556U
#define RT_TAG_ROOT 0x544F4F52U
#define RT_TAG_DELE 0x454C4544U
#define RT_TAG_PUBK 0x4B425550U
#define RT_TAG_MINT 0x544E494DU
#define RT_TAG_MAXT 0x5458414DU

#define RT_HEADER_BYTES 12U
#define RT_MESSAGE_MAX_TAGS 16U

typedef struct {
    const uint8_t *data;
    size_t length;
} rt_value_t;

static const uint8_t rt_magic[8] = {
    'R', 'O', 'U', 'G', 'H', 'T', 'I', 'M'
};

static uint32_t rt_read_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rt_read_le64(const uint8_t *p) {
    return (uint64_t)rt_read_le32(p) |
           ((uint64_t)rt_read_le32(p + 4U) << 32);
}

static void rt_write_le32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static int rt_parse_packet(const uint8_t *packet, size_t packet_length,
                           const uint8_t **message, size_t *message_length) {
    if (packet == NULL || message == NULL || message_length == NULL ||
        packet_length < RT_HEADER_BYTES ||
        packet_length > ASTEROID_ROUGHTIME_PACKET_BYTES ||
        memcmp(packet, rt_magic, sizeof(rt_magic)) != 0)
        return 0;
    uint32_t declared = rt_read_le32(packet + 8U);
    if ((size_t)declared != packet_length - RT_HEADER_BYTES)
        return 0;
    *message = packet + RT_HEADER_BYTES;
    *message_length = (size_t)declared;
    return 1;
}

/* Roughtime maps are bounded, sorted, duplicate-free tag/value tables. */
static int rt_parse_message(const uint8_t *message, size_t message_length,
                            uint32_t tags[RT_MESSAGE_MAX_TAGS],
                            rt_value_t values[RT_MESSAGE_MAX_TAGS],
                            size_t *count_out) {
    if (message == NULL || tags == NULL || values == NULL ||
        count_out == NULL || message_length < 8U)
        return 0;
    uint32_t count = rt_read_le32(message);
    if (count == 0U || count > RT_MESSAGE_MAX_TAGS ||
        (size_t)count > message_length / 8U)
        return 0;
    size_t header_length = (size_t)count * 8U;
    if (header_length > message_length) return 0;
    const uint8_t *offsets = message + 4U;
    const uint8_t *tag_bytes = message + 4U + ((size_t)count - 1U) * 4U;
    const uint8_t *value_bytes = message + header_length;
    size_t value_length = message_length - header_length;
    uint32_t previous_tag = 0U;
    uint32_t previous_offset = 0U;

    for (uint32_t i = 0U; i < count; ++i) {
        uint32_t offset = i == 0U ? 0U :
            rt_read_le32(offsets + ((size_t)i - 1U) * 4U);
        uint32_t tag = rt_read_le32(tag_bytes + (size_t)i * 4U);
        if ((size_t)offset > value_length || (offset & 3U) != 0U ||
            (i != 0U && (tag <= previous_tag || offset < previous_offset)))
            return 0;
        uint32_t next_offset = i + 1U < count
            ? rt_read_le32(offsets + (size_t)i * 4U)
            : (uint32_t)value_length;
        if ((size_t)next_offset > value_length || next_offset < offset ||
            (i + 1U < count && (next_offset & 3U) != 0U))
            return 0;
        tags[i] = tag;
        values[i].data = value_bytes + offset;
        values[i].length = (size_t)(next_offset - offset);
        previous_tag = tag;
        previous_offset = offset;
    }
    *count_out = (size_t)count;
    return 1;
}

static const rt_value_t *rt_find(const uint32_t *tags,
                                 const rt_value_t *values,
                                 size_t count, uint32_t wanted) {
    for (size_t i = 0U; i < count; ++i)
        if (tags[i] == wanted) return &values[i];
    return NULL;
}

static int rt_hash32(const uint8_t *input, size_t input_length,
                     uint8_t output[32]) {
    uint8_t digest[SHA512_DIGEST_LENGTH];
    unsigned int digest_length = 0U;
    int ok = EVP_Digest(input, input_length, digest, &digest_length,
                        EVP_sha512(), NULL) == 1 &&
             digest_length == SHA512_DIGEST_LENGTH;
    if (ok) memcpy(output, digest, 32U);
    OPENSSL_cleanse(digest, sizeof(digest));
    return ok;
}

static int rt_verify_ed25519(const uint8_t public_key[32],
                             const uint8_t signature[64],
                             const char *context, size_t context_length,
                             const uint8_t *value, size_t value_length) {
    uint8_t signed_message[ASTEROID_ROUGHTIME_PACKET_BYTES + 64U];
    if (public_key == NULL || signature == NULL || context == NULL ||
        (value_length != 0U && value == NULL) ||
        context_length > sizeof(signed_message) ||
        value_length > sizeof(signed_message) - context_length)
        return 0;
    memcpy(signed_message, context, context_length);
    if (value_length != 0U)
        memcpy(signed_message + context_length, value, value_length);

    EVP_PKEY *key = EVP_PKEY_new_raw_public_key(
        EVP_PKEY_ED25519, NULL, public_key, 32U);
    EVP_MD_CTX *context_state = EVP_MD_CTX_new();
    int ok = key != NULL && context_state != NULL &&
        EVP_DigestVerifyInit(context_state, NULL, NULL, NULL, key) == 1 &&
        EVP_DigestVerify(context_state, signature, 64U, signed_message,
                         context_length + value_length) == 1;
    EVP_MD_CTX_free(context_state);
    EVP_PKEY_free(key);
    OPENSSL_cleanse(signed_message, context_length + value_length);
    return ok;
}

static int rt_verify_request(const uint8_t *request, size_t request_length,
                             const uint8_t nonce[32],
                             const uint8_t pinned_key[32]) {
    const uint8_t *message = NULL;
    size_t message_length = 0U;
    uint32_t tags[RT_MESSAGE_MAX_TAGS];
    rt_value_t values[RT_MESSAGE_MAX_TAGS];
    size_t count = 0U;
    uint8_t key_input[33], key_id[32];
    if (!rt_parse_packet(request, request_length, &message, &message_length) ||
        !rt_parse_message(message, message_length, tags, values, &count))
        return 0;
    const rt_value_t *ver = rt_find(tags, values, count, RT_TAG_VER);
    const rt_value_t *srv = rt_find(tags, values, count, RT_TAG_SRV);
    const rt_value_t *nonc = rt_find(tags, values, count, RT_TAG_NONC);
    const rt_value_t *type = rt_find(tags, values, count, RT_TAG_TYPE);
    if (ver == NULL || srv == NULL || nonc == NULL || type == NULL ||
        ver->length != 4U || rt_read_le32(ver->data) != 1U ||
        srv->length != 32U || nonc->length != 32U ||
        type->length != 4U || rt_read_le32(type->data) != 0U ||
        CRYPTO_memcmp(nonc->data, nonce, 32U) != 0)
        return 0;
    key_input[0] = 0xFFU;
    memcpy(key_input + 1U, pinned_key, 32U);
    int ok = rt_hash32(key_input, sizeof(key_input), key_id) &&
             CRYPTO_memcmp(srv->data, key_id, 32U) == 0;
    OPENSSL_cleanse(key_input, sizeof(key_input));
    OPENSSL_cleanse(key_id, sizeof(key_id));
    return ok;
}

int32_t asteroid_roughtime_build_request(
    const uint8_t nonce[ASTEROID_ROUGHTIME_NONCE_BYTES],
    const uint8_t pinned_server_key[ASTEROID_ROUGHTIME_PUBLIC_KEY_BYTES],
    uint8_t *packet, size_t packet_capacity, size_t *packet_length) {
    if (nonce == NULL || pinned_server_key == NULL || packet == NULL ||
        packet_length == NULL ||
        packet_capacity < ASTEROID_ROUGHTIME_PACKET_BYTES)
        return -22;

    uint8_t key_input[33], key_id[32];
    key_input[0] = 0xFFU;
    memcpy(key_input + 1U, pinned_server_key, 32U);
    if (!rt_hash32(key_input, sizeof(key_input), key_id)) {
        OPENSSL_cleanse(key_input, sizeof(key_input));
        return -5;
    }

    memset(packet, 0, ASTEROID_ROUGHTIME_PACKET_BYTES);
    memcpy(packet, rt_magic, sizeof(rt_magic));
    rt_write_le32(packet + 8U, ASTEROID_ROUGHTIME_MESSAGE_BYTES);
    uint8_t *message = packet + RT_HEADER_BYTES;
    rt_write_le32(message, 5U);
    rt_write_le32(message + 4U, 4U);
    rt_write_le32(message + 8U, 36U);
    rt_write_le32(message + 12U, 68U);
    rt_write_le32(message + 16U, 72U);
    rt_write_le32(message + 20U, RT_TAG_VER);
    rt_write_le32(message + 24U, RT_TAG_SRV);
    rt_write_le32(message + 28U, RT_TAG_NONC);
    rt_write_le32(message + 32U, RT_TAG_TYPE);
    rt_write_le32(message + 36U, RT_TAG_ZZZZ);
    uint8_t *values = message + 40U;
    rt_write_le32(values, 1U);
    memcpy(values + 4U, key_id, 32U);
    memcpy(values + 36U, nonce, 32U);
    rt_write_le32(values + 68U, 0U);
    /* The final 912-byte ZZZZ value pads the Roughtime message to 1024 bytes. */
    *packet_length = ASTEROID_ROUGHTIME_PACKET_BYTES;
    OPENSSL_cleanse(key_input, sizeof(key_input));
    OPENSSL_cleanse(key_id, sizeof(key_id));
    return 0;
}

int32_t asteroid_roughtime_verify_response(
    const uint8_t *request_packet, size_t request_length,
    const uint8_t *response_packet, size_t response_length,
    const uint8_t nonce[ASTEROID_ROUGHTIME_NONCE_BYTES],
    const uint8_t pinned_server_key[ASTEROID_ROUGHTIME_PUBLIC_KEY_BYTES],
    uint32_t maximum_radius_seconds,
    asteroid_roughtime_sample_t *sample) {
    if (request_packet == NULL || response_packet == NULL || nonce == NULL ||
        pinned_server_key == NULL || sample == NULL ||
        maximum_radius_seconds == 0U ||
        maximum_radius_seconds > ASTEROID_ROUGHTIME_MAX_RADIUS_SECONDS ||
        response_length > request_length ||
        !rt_verify_request(request_packet, request_length, nonce,
                           pinned_server_key))
        return -22;

    const uint8_t *response = NULL;
    size_t response_message_length = 0U;
    uint32_t tags[RT_MESSAGE_MAX_TAGS];
    rt_value_t values[RT_MESSAGE_MAX_TAGS];
    size_t count = 0U;
    if (!rt_parse_packet(response_packet, response_length, &response,
                         &response_message_length) ||
        !rt_parse_message(response, response_message_length, tags, values,
                          &count))
        return -74;

    const rt_value_t *signature = rt_find(tags, values, count, RT_TAG_SIG);
    const rt_value_t *echoed_nonce = rt_find(tags, values, count, RT_TAG_NONC);
    const rt_value_t *type = rt_find(tags, values, count, RT_TAG_TYPE);
    const rt_value_t *path = rt_find(tags, values, count, RT_TAG_PATH);
    const rt_value_t *srep = rt_find(tags, values, count, RT_TAG_SREP);
    const rt_value_t *cert = rt_find(tags, values, count, RT_TAG_CERT);
    const rt_value_t *index = rt_find(tags, values, count, RT_TAG_INDX);
    if (signature == NULL || echoed_nonce == NULL || type == NULL ||
        path == NULL || srep == NULL || cert == NULL || index == NULL ||
        signature->length != 64U || echoed_nonce->length != 32U ||
        type->length != 4U || rt_read_le32(type->data) != 1U ||
        path->length % 32U != 0U ||
        path->length > ASTEROID_ROUGHTIME_MAX_PATH_NODES * 32U ||
        srep->length == 0U || cert->length == 0U || index->length != 4U ||
        CRYPTO_memcmp(echoed_nonce->data, nonce, 32U) != 0)
        return -74;

    uint32_t srep_tags[RT_MESSAGE_MAX_TAGS], cert_tags[RT_MESSAGE_MAX_TAGS];
    uint32_t dele_tags[RT_MESSAGE_MAX_TAGS];
    rt_value_t srep_values[RT_MESSAGE_MAX_TAGS], cert_values[RT_MESSAGE_MAX_TAGS];
    rt_value_t dele_values[RT_MESSAGE_MAX_TAGS];
    size_t srep_count = 0U, cert_count = 0U, dele_count = 0U;
    if (!rt_parse_message(srep->data, srep->length, srep_tags, srep_values,
                          &srep_count) ||
        !rt_parse_message(cert->data, cert->length, cert_tags, cert_values,
                          &cert_count))
        return -74;

    const rt_value_t *srep_ver = rt_find(srep_tags, srep_values, srep_count,
                                         RT_TAG_VER);
    const rt_value_t *radi = rt_find(srep_tags, srep_values, srep_count,
                                     RT_TAG_RADI);
    const rt_value_t *midp = rt_find(srep_tags, srep_values, srep_count,
                                     RT_TAG_MIDP);
    const rt_value_t *versions = rt_find(srep_tags, srep_values, srep_count,
                                         RT_TAG_VERS);
    const rt_value_t *root = rt_find(srep_tags, srep_values, srep_count,
                                     RT_TAG_ROOT);
    const rt_value_t *delegation_signature =
        rt_find(cert_tags, cert_values, cert_count, RT_TAG_SIG);
    const rt_value_t *delegation =
        rt_find(cert_tags, cert_values, cert_count, RT_TAG_DELE);
    if (srep_ver == NULL || radi == NULL || midp == NULL ||
        versions == NULL || root == NULL || delegation_signature == NULL ||
        delegation == NULL || srep_ver->length != 4U ||
        rt_read_le32(srep_ver->data) != 1U || radi->length != 4U ||
        midp->length != 8U || versions->length == 0U ||
        versions->length % 4U != 0U || versions->length > 128U ||
        root->length != 32U || delegation_signature->length != 64U ||
        delegation->length == 0U)
        return -74;

    uint32_t radius = rt_read_le32(radi->data);
    uint64_t midpoint = rt_read_le64(midp->data);
    if (radius == 0U || radius > maximum_radius_seconds ||
        midpoint <= (uint64_t)radius ||
        midpoint > UINT64_MAX - (uint64_t)radius)
        return -74;
    int version_found = 0;
    uint32_t previous_version = 0U;
    for (size_t offset = 0U; offset < versions->length; offset += 4U) {
        uint32_t version = rt_read_le32(versions->data + offset);
        if ((offset != 0U && version <= previous_version)) return -74;
        if (version == 1U) version_found = 1;
        previous_version = version;
    }
    if (!version_found) return -74;

    if (!rt_parse_message(delegation->data, delegation->length,
                          dele_tags, dele_values, &dele_count))
        return -74;
    const rt_value_t *delegated_key =
        rt_find(dele_tags, dele_values, dele_count, RT_TAG_PUBK);
    const rt_value_t *mint =
        rt_find(dele_tags, dele_values, dele_count, RT_TAG_MINT);
    const rt_value_t *maxt =
        rt_find(dele_tags, dele_values, dele_count, RT_TAG_MAXT);
    if (delegated_key == NULL || mint == NULL || maxt == NULL ||
        delegated_key->length != 32U || mint->length != 8U ||
        maxt->length != 8U)
        return -74;
    uint64_t minimum_time = rt_read_le64(mint->data);
    uint64_t maximum_time = rt_read_le64(maxt->data);
    /* The delegated key must cover the complete authenticated time interval,
       not only its midpoint; otherwise uncertainty can cross key expiry. */
    uint64_t earliest_time = midpoint - (uint64_t)radius;
    uint64_t latest_time = midpoint + (uint64_t)radius;
    if (minimum_time > earliest_time || latest_time > maximum_time)
        return -74;

    static const char delegation_context[] =
        "Roughtime v1 delegation signature";
    static const char response_context[] =
        "Roughtime v1 response signature";
    if (!rt_verify_ed25519(pinned_server_key,
            delegation_signature->data, delegation_context,
            sizeof(delegation_context), delegation->data, delegation->length) ||
        !rt_verify_ed25519(delegated_key->data, signature->data,
            response_context, sizeof(response_context), srep->data,
            srep->length))
        return -13;

    /* Validate the RFC 10049 Merkle inclusion proof for the exact request. */
    uint8_t leaf_input[1U + ASTEROID_ROUGHTIME_PACKET_BYTES];
    uint8_t current_hash[32], hash_input[65], next_hash[32];
    if (request_length > ASTEROID_ROUGHTIME_PACKET_BYTES) return -74;
    leaf_input[0] = 0U;
    memcpy(leaf_input + 1U, request_packet, request_length);
    if (!rt_hash32(leaf_input, request_length + 1U, current_hash)) {
        OPENSSL_cleanse(leaf_input, sizeof(leaf_input));
        return -5;
    }
    uint32_t leaf_index = rt_read_le32(index->data);
    for (size_t node = 0U; node < path->length / 32U; ++node) {
        hash_input[0] = 1U;
        const uint8_t *sibling = path->data + node * 32U;
        if ((leaf_index & 1U) == 0U) {
            memcpy(hash_input + 1U, current_hash, 32U);
            memcpy(hash_input + 33U, sibling, 32U);
        } else {
            memcpy(hash_input + 1U, sibling, 32U);
            memcpy(hash_input + 33U, current_hash, 32U);
        }
        if (!rt_hash32(hash_input, sizeof(hash_input), next_hash)) {
            OPENSSL_cleanse(leaf_input, sizeof(leaf_input));
            OPENSSL_cleanse(current_hash, sizeof(current_hash));
            OPENSSL_cleanse(hash_input, sizeof(hash_input));
            return -5;
        }
        memcpy(current_hash, next_hash, sizeof(current_hash));
        leaf_index >>= 1U;
    }
    int merkle_ok = leaf_index == 0U &&
        CRYPTO_memcmp(current_hash, root->data, 32U) == 0;
    OPENSSL_cleanse(leaf_input, sizeof(leaf_input));
    OPENSSL_cleanse(current_hash, sizeof(current_hash));
    OPENSSL_cleanse(hash_input, sizeof(hash_input));
    OPENSSL_cleanse(next_hash, sizeof(next_hash));
    if (!merkle_ok) return -13;

    uint8_t key_input[33];
    key_input[0] = 0xFFU;
    memcpy(key_input + 1U, pinned_server_key, 32U);
    if (!rt_hash32(key_input, sizeof(key_input), sample->server_key_id)) {
        OPENSSL_cleanse(key_input, sizeof(key_input));
        return -5;
    }
    OPENSSL_cleanse(key_input, sizeof(key_input));
    sample->midpoint_utc_seconds = midpoint;
    sample->radius_seconds = radius;
    sample->server_count = 1U;
    return 0;
}
