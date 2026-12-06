#ifndef ASTEROID_X509_VERIFY_H
#define ASTEROID_X509_VERIFY_H

#include <stdint.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>
#include <asteroid/trusted_time.h>

/* Verify the full chain at both ends of the authenticated UTC uncertainty
 * interval. A peer is accepted only when every instant in that interval is
 * inside the chain's validity windows. CRL checking is mandatory and must be
 * satisfied by CRLs already loaded into trust_store. */
int32_t asteroid_x509_verify_server(
    X509_STORE *trust_store,
    X509 *leaf,
    STACK_OF(X509) *untrusted_chain,
    const char *hostname,
    const asteroid_trusted_time_snapshot_t *trusted_time,
    uint64_t current_monotonic_ticks,
    uint64_t maximum_uncertainty_milliseconds);

#endif
