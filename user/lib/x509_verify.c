#include <asteroid/x509_verify.h>
#include <stdint.h>
#include <stddef.h>
#include <time.h>

static int verify_chain_at(
    X509_STORE *trust_store, X509 *leaf, STACK_OF(X509) *untrusted_chain,
    const char *hostname, time_t verify_time) {
    X509_STORE_CTX *context = X509_STORE_CTX_new();
    if (context == NULL) return 0;
    if (X509_STORE_CTX_init(context, trust_store, leaf, untrusted_chain) != 1) {
        X509_STORE_CTX_free(context);
        return 0;
    }

    X509_VERIFY_PARAM *param = X509_STORE_CTX_get0_param(context);
    int configured =
        X509_VERIFY_PARAM_set_purpose(param, X509_PURPOSE_SSL_SERVER) == 1 &&
        X509_VERIFY_PARAM_set_flags(param,
            X509_V_FLAG_X509_STRICT | X509_V_FLAG_CRL_CHECK) == 1 &&
        X509_VERIFY_PARAM_set1_host(param, hostname, 0U) == 1;
    X509_VERIFY_PARAM_set_hostflags(param, X509_CHECK_FLAG_NEVER_CHECK_SUBJECT);
    X509_VERIFY_PARAM_set_auth_level(param, 2);
    X509_VERIFY_PARAM_set_depth(param, 4);
    X509_VERIFY_PARAM_set_time(param, verify_time);

    int verified = configured && X509_verify_cert(context) == 1;
    X509_STORE_CTX_free(context);
    return verified;
}

int32_t asteroid_x509_verify_server(
    X509_STORE *trust_store, X509 *leaf, STACK_OF(X509) *untrusted_chain,
    const char *hostname, const asteroid_trusted_time_snapshot_t *trusted_time,
    uint64_t current_monotonic_ticks,
    uint64_t maximum_uncertainty_milliseconds) {
    if (trust_store == NULL || leaf == NULL || hostname == NULL ||
        hostname[0] == '\0' || trusted_time == NULL)
        return -22;

    asteroid_trusted_time_now_t now;
    int32_t time_result = asteroid_trusted_time_snapshot_get(
        trusted_time, current_monotonic_ticks,
        maximum_uncertainty_milliseconds, &now);
    if (time_result != 0) return time_result;

    time_t earliest = (time_t)now.earliest_utc_seconds;
    time_t latest = (time_t)now.latest_utc_seconds;
    if (earliest < 0 || latest < 0 ||
        (uint64_t)earliest != now.earliest_utc_seconds ||
        (uint64_t)latest != now.latest_utc_seconds)
        return -34;

    /* Checking both endpoints is equivalent to requiring the entire bounded
       UTC interval to lie inside every certificate validity interval. */
    if (!verify_chain_at(trust_store, leaf, untrusted_chain, hostname, earliest) ||
        !verify_chain_at(trust_store, leaf, untrusted_chain, hostname, latest))
        return -13;
    return 0;
}
