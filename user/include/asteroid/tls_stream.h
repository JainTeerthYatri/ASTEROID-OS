#ifndef ASTEROID_TLS_STREAM_H
#define ASTEROID_TLS_STREAM_H

#include <asteroid/stream.h>
#include <openssl/ssl.h>
#include <stdint.h>

/* Attach a blocking Ring 3 TCP BIO to an OpenSSL client SSL object. */
int32_t asteroid_tls_stream_attach(SSL *ssl, uint32_t remote_ipv4,
                                   uint16_t remote_port, uint16_t local_port,
                                   uint64_t timeout_ticks);

#endif
