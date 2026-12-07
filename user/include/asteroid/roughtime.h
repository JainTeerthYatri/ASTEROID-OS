#ifndef ASTEROID_ROUGHTIME_H
#define ASTEROID_ROUGHTIME_H

#include <stddef.h>
#include <stdint.h>

#define ASTEROID_ROUGHTIME_NONCE_BYTES 32U
#define ASTEROID_ROUGHTIME_PUBLIC_KEY_BYTES 32U
#define ASTEROID_ROUGHTIME_MESSAGE_BYTES 1024U
#define ASTEROID_ROUGHTIME_PACKET_BYTES (12U + ASTEROID_ROUGHTIME_MESSAGE_BYTES)
#define ASTEROID_ROUGHTIME_MAX_PATH_NODES 32U
#define ASTEROID_ROUGHTIME_MAX_SERVERS 8U
#define ASTEROID_ROUGHTIME_MAX_RADIUS_SECONDS 3600U

typedef struct {
    uint64_t midpoint_utc_seconds;
    uint32_t radius_seconds;
    uint32_t server_count;
    uint8_t server_key_id[32];
} asteroid_roughtime_sample_t;

typedef struct {
    uint32_t ipv4; /* network-order numeric form */
    uint16_t port;
    uint8_t public_key[32];
    uint8_t operator_id[32]; /* distinct, image-pinned operator identity */
} asteroid_roughtime_server_t;

typedef struct {
    uint64_t next_retry_ticks;
    uint64_t last_seen_ticks;
    uint32_t retry_interval_ticks;
    uint32_t initialized;
} asteroid_roughtime_backoff_t;

#define ASTEROID_ROUGHTIME_INITIAL_BACKOFF_TICKS 100U
#define ASTEROID_ROUGHTIME_MAX_BACKOFF_TICKS 8640000U

/* Build an RFC 10049 Roughtime v1 UDP request (1024-byte packet). */
int32_t asteroid_roughtime_build_request(
    const uint8_t nonce[ASTEROID_ROUGHTIME_NONCE_BYTES],
    const uint8_t pinned_server_key[ASTEROID_ROUGHTIME_PUBLIC_KEY_BYTES],
    uint8_t *packet, size_t packet_capacity, size_t *packet_length);

/* Verify packet framing, nonce, delegated Ed25519 signatures, Merkle proof,
   key validity interval, and bounded time radius. No clock is trusted here. */
int32_t asteroid_roughtime_verify_response(
    const uint8_t *request_packet, size_t request_length,
    const uint8_t *response_packet, size_t response_length,
    const uint8_t nonce[ASTEROID_ROUGHTIME_NONCE_BYTES],
    const uint8_t pinned_server_key[ASTEROID_ROUGHTIME_PUBLIC_KEY_BYTES],
    uint32_t maximum_radius_seconds,
    asteroid_roughtime_sample_t *sample);

/* Query a pinned Roughtime server over ASTEROID Ring 3 TCP. server_ipv4 is
   the network-order numeric form (for example 192.0.2.1 = 0xC0000201).
   The current TCP stack supports directly connected IPv4 peers only; no
   DNS/gateway fallback. Requires NETWORK_SEND, NETWORK_RECEIVE, and RANDOM. */
int32_t asteroid_roughtime_query_tcp_with_nonce(
    uint16_t local_port, uint32_t server_ipv4, uint16_t server_port,
    const uint8_t pinned_server_key[ASTEROID_ROUGHTIME_PUBLIC_KEY_BYTES],
    const uint8_t nonce[ASTEROID_ROUGHTIME_NONCE_BYTES],
    uint32_t timeout_ticks, uint32_t maximum_radius_seconds,
    asteroid_roughtime_sample_t *sample,
    uint8_t *response_packet, size_t response_capacity,
    size_t *response_length);

int32_t asteroid_roughtime_query_tcp(
    uint16_t local_port, uint32_t server_ipv4, uint16_t server_port,
    const uint8_t pinned_server_key[ASTEROID_ROUGHTIME_PUBLIC_KEY_BYTES],
    uint32_t timeout_ticks, uint32_t maximum_radius_seconds,
    asteroid_roughtime_sample_t *sample);

/* Deterministic causal-order and interval aggregation for a complete two-pass set. */
int32_t asteroid_roughtime_consensus(
    const asteroid_roughtime_sample_t *measurements, size_t measurement_count,
    const asteroid_roughtime_server_t *servers, size_t server_count,
    const size_t *server_order, uint32_t maximum_radius_seconds,
    asteroid_roughtime_sample_t *sample);

/* RFC 10049 client sequence: at least three distinct pinned operators,
   queried twice in the same order with response-chained nonces. */
int32_t asteroid_roughtime_measurement_tcp(
    uint16_t local_port_base,
    const asteroid_roughtime_server_t *servers, size_t server_count,
    uint32_t timeout_ticks, uint32_t maximum_radius_seconds,
    asteroid_roughtime_backoff_t *backoff,
    asteroid_roughtime_sample_t *sample);

#endif
