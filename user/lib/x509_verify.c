#include <asteroid/x509_verify.h>
#include <asteroid/syscall.h>
#include <stdint.h>
#include <stddef.h>
#include <time.h>
#include <openssl/x509v3.h>

static int verify_chain_at(
    X509_STORE *trust_store, X509 *leaf, STACK_OF(X509) *untrusted_chain,
    const char *hostname, size_t hostname_length, time_t verify_time) {
    X509_STORE_CTX *context = X509_STORE_CTX_new();
    if (context == NULL) return 0;
    if (X509_STORE_CTX_init(context, trust_store, leaf, untrusted_chain) != 1) {
        X509_STORE_CTX_free(context);
        return 0;
    }

    X509_VERIFY_PARAM *param = X509_STORE_CTX_get0_param(context);
    if (param == NULL) {
        X509_STORE_CTX_free(context);
        return 0;
    }
    X509_VERIFY_PARAM_set_hostflags(param,
        X509_CHECK_FLAG_NEVER_CHECK_SUBJECT |
        X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS);
    int configured =
        X509_VERIFY_PARAM_set_purpose(param, X509_PURPOSE_SSL_SERVER) == 1 &&
        X509_VERIFY_PARAM_set_flags(param,
            X509_V_FLAG_X509_STRICT | X509_V_FLAG_CRL_CHECK |
            X509_V_FLAG_CRL_CHECK_ALL) == 1 &&
        X509_VERIFY_PARAM_set1_host(param, hostname, hostname_length) == 1;
    X509_VERIFY_PARAM_set_auth_level(param, 2);
    configured = configured && X509_VERIFY_PARAM_get_auth_level(param) == 2;
    X509_VERIFY_PARAM_set_depth(param, 4);
    X509_VERIFY_PARAM_set_time(param, verify_time);

    int verified = configured && X509_verify_cert(context) == 1;
    X509_STORE_CTX_free(context);
    return verified;
}

static int64_t x509_current_monotonic_ticks(void) {
    register uint64_t number __asm__("rax") = ASTEROID_SYS_TICKS;
    __asm__ volatile ("int $0x80" : "+a"(number) : :
                      "memory", "rcx", "r11");
    return (int64_t)number;
}

int32_t asteroid_x509_verify_server(
    X509_STORE *trust_store, X509 *leaf, STACK_OF(X509) *untrusted_chain,
    const char *hostname, const asteroid_trusted_time_snapshot_t *trusted_time,
    uint64_t maximum_uncertainty_milliseconds) {
    if (trust_store == NULL || leaf == NULL || hostname == NULL ||
        trusted_time == NULL)
        return -22;
    size_t hostname_length = 0U;
    while (hostname_length <= 253U && hostname[hostname_length] != '\0')
        ++hostname_length;
    if (hostname_length == 0U || hostname_length > 253U) return -22;

    int64_t ticks_signed = x509_current_monotonic_ticks();
    if (ticks_signed < 0) return -5;
    asteroid_trusted_time_now_t now;
    int32_t time_result = asteroid_trusted_time_snapshot_get(
        trusted_time, (uint64_t)ticks_signed,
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
    if (!verify_chain_at(trust_store, leaf, untrusted_chain, hostname,
                         hostname_length, earliest) ||
        !verify_chain_at(trust_store, leaf, untrusted_chain, hostname,
                         hostname_length, latest))
        return -13;
    return 0;
}
