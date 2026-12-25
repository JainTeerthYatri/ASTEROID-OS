#ifndef ASTEROID_TLS_STREAM_H
#define ASTEROID_TLS_STREAM_H

#include <asteroid/stream.h>
#include <asteroid/x509_verify.h>
#include <openssl/ssl.h>
#include <stdint.h>

/* Peer policy and all referenced objects are caller-owned and must remain
   valid until SSL_free() releases the SSL object. The verifier uses
   authenticated trusted time, SAN-only hostname matching, strict chain
   validation, and mandatory CRL checking. */
typedef struct {
    X509_STORE *trust_store;
    const asteroid_trusted_time_snapshot_t *trusted_time;
    const char *hostname;
    uint64_t maximum_uncertainty_milliseconds;
} asteroid_tls_peer_policy_t;

/* Install fail-closed peer verification and SNI before the handshake. */
int32_t asteroid_tls_stream_set_peer_policy(
    SSL *ssl, const asteroid_tls_peer_policy_t *policy);

/* Attach a blocking Ring 3 TCP BIO to an OpenSSL client SSL object. */
int32_t asteroid_tls_stream_attach(SSL *ssl, uint32_t remote_ipv4,
                                   uint16_t remote_port, uint16_t local_port,
                                   uint64_t timeout_ticks);

#endif
