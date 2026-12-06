#include <asteroid/random.h>
#include <asteroid/openssl_rand.h>
#include <asteroid/roughtime.h>
#include <asteroid/trusted_time.h>
#include <asteroid/syscall.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>
#include <openssl/x509v3.h>
#include <stdint.h>
#include <string.h>
#include <stddef.h>
#include <sys/time.h>
#include <time.h>
#include "openssl_test_certs.h"

static void asteroid_exit(int32_t status) {
    register uint64_t rax __asm__("rax") = ASTEROID_SYS_EXIT;
    register uint64_t rdi __asm__("rdi") = (uint64_t)(int64_t)status;
    __asm__ volatile ("int $0x80" : "+a"(rax) : "D"(rdi) :
                      "memory", "rcx", "r11");
    for (;;) __asm__ volatile ("pause");
}

static int verify_leaf(X509_STORE *store, X509 *leaf,
                       const char *hostname, time_t verify_time,
                       unsigned long extra_flags) {
    X509_STORE_CTX *context = X509_STORE_CTX_new();
    if (context == NULL) return 0;
    if (X509_STORE_CTX_init(context, store, leaf, NULL) != 1) {
        X509_STORE_CTX_free(context);
        return 0;
    }

    X509_VERIFY_PARAM *param = X509_STORE_CTX_get0_param(context);
    int configured =
        X509_VERIFY_PARAM_set_purpose(param, X509_PURPOSE_SSL_SERVER) == 1 &&
        X509_VERIFY_PARAM_set_flags(param, X509_V_FLAG_X509_STRICT | extra_flags) == 1 &&
        X509_VERIFY_PARAM_set1_host(param, hostname, 0U) == 1;
    X509_VERIFY_PARAM_set_hostflags(param, X509_CHECK_FLAG_NEVER_CHECK_SUBJECT);
    X509_VERIFY_PARAM_set_auth_level(param, 2);
    X509_VERIFY_PARAM_set_depth(param, 4);
    X509_VERIFY_PARAM_set_time(param, verify_time);

    int result = configured ? X509_verify_cert(context) : 0;
    X509_STORE_CTX_free(context);
    return result == 1;
}

static int mlkem_round_trip(void) {
    EVP_PKEY_CTX *keygen = EVP_PKEY_CTX_new_from_name(NULL, "ML-KEM-768", NULL);
    EVP_PKEY *key = NULL;
    EVP_PKEY_CTX *encapsulator = NULL;
    EVP_PKEY_CTX *decapsulator = NULL;
    unsigned char *ciphertext = NULL;
    unsigned char *secret = NULL;
    unsigned char *decapsulated = NULL;
    size_t ciphertext_length = 0U;
    size_t secret_length = 0U;
    size_t decapsulated_length = 0U;
    int ok = 0;

    if (keygen == NULL || EVP_PKEY_keygen_init(keygen) <= 0 ||
        EVP_PKEY_generate(keygen, &key) <= 0) goto cleanup;

    encapsulator = EVP_PKEY_CTX_new_from_pkey(NULL, key, NULL);
    if (encapsulator == NULL || EVP_PKEY_encapsulate_init(encapsulator, NULL) <= 0)
        goto cleanup;

    if (EVP_PKEY_encapsulate(encapsulator, NULL, &ciphertext_length,
                             NULL, &secret_length) <= 0 ||
        ciphertext_length == 0U || secret_length == 0U)
        goto cleanup;

    ciphertext = OPENSSL_malloc(ciphertext_length);
    secret = OPENSSL_malloc(secret_length);
    if (ciphertext == NULL || secret == NULL ||
        EVP_PKEY_encapsulate(encapsulator, ciphertext, &ciphertext_length,
                             secret, &secret_length) <= 0)
        goto cleanup;

    decapsulator = EVP_PKEY_CTX_new_from_pkey(NULL, key, NULL);
    if (decapsulator == NULL ||
        EVP_PKEY_decapsulate_init(decapsulator, NULL) <= 0)
        goto cleanup;

    if (EVP_PKEY_decapsulate(decapsulator, NULL, &decapsulated_length,
                             ciphertext, ciphertext_length) <= 0 ||
        decapsulated_length != secret_length)
        goto cleanup;

    decapsulated = OPENSSL_malloc(decapsulated_length);
    if (decapsulated == NULL ||
        EVP_PKEY_decapsulate(decapsulator, decapsulated,
                             &decapsulated_length, ciphertext,
                             ciphertext_length) <= 0)
        goto cleanup;

    ok = decapsulated_length == secret_length &&
         CRYPTO_memcmp(secret, decapsulated, secret_length) == 0;

cleanup:
    if (secret != NULL) OPENSSL_clear_free(secret, secret_length);
    if (decapsulated != NULL) OPENSSL_clear_free(decapsulated, decapsulated_length);
    OPENSSL_free(ciphertext);
    EVP_PKEY_CTX_free(decapsulator);
    EVP_PKEY_CTX_free(encapsulator);
    EVP_PKEY_free(key);
    EVP_PKEY_CTX_free(keygen);
    return ok;
}

static int trusted_time_snapshot_tests(void) {
    asteroid_trusted_time_snapshot_t snapshot = {0};
    asteroid_roughtime_sample_t sample = {0};
    asteroid_trusted_time_now_t now;
    sample.midpoint_utc_seconds = 1900000000ULL;
    sample.radius_seconds = 3U;
    memset(sample.server_key_id, 0xA5, sizeof(sample.server_key_id));

    if (asteroid_trusted_time_snapshot_accept(&snapshot, &sample,
            1000U, 60000U) != 0 || snapshot.generation != 1U)
        return 0;
    if (asteroid_trusted_time_snapshot_get(&snapshot, 1100U,
            10000U, &now) != 0 ||
        now.utc_seconds != 1900000001ULL ||
        now.uncertainty_milliseconds == 0U ||
        now.earliest_utc_seconds > now.utc_seconds ||
        now.latest_utc_seconds < now.utc_seconds)
        return 0;

    sample.midpoint_utc_seconds = 1900000001ULL;
    if (asteroid_trusted_time_snapshot_accept(&snapshot, &sample,
            1100U, 60000U) != 0 || snapshot.generation != 2U)
        return 0;

    sample.midpoint_utc_seconds = 1899990000ULL;
    if (asteroid_trusted_time_snapshot_accept(&snapshot, &sample,
            1200U, 60000U) != -34)
        return 0;
    if (asteroid_trusted_time_snapshot_get(&snapshot, 61100U,
            UINT64_MAX, &now) != -11)
        return 0;
    if (asteroid_trusted_time_snapshot_accept(&snapshot, &sample,
            1200U, UINT64_MAX) != -22)
        return 0;
    return 1;
}

static int roughtime_request_tests(void) {
    unsigned char nonce[ASTEROID_ROUGHTIME_NONCE_BYTES];
    unsigned char server_key[ASTEROID_ROUGHTIME_PUBLIC_KEY_BYTES];
    unsigned char request[ASTEROID_ROUGHTIME_PACKET_BYTES];
    asteroid_roughtime_sample_t sample;
    size_t request_length = 0U;
    memset(server_key, 0x42, sizeof(server_key));
    if (asteroid_random_bytes(nonce, sizeof(nonce)) != 0 ||
        asteroid_roughtime_build_request(nonce, server_key, request,
            sizeof(request), &request_length) != 0 ||
        request_length != ASTEROID_ROUGHTIME_PACKET_BYTES ||
        memcmp(request, "ROUGHTIM", 8U) != 0)
        return 0;

    /* A request is not a response; malformed/truncated input must fail closed. */
    if (asteroid_roughtime_verify_response(request, request_length,
            request, request_length, nonce, server_key, 60U, &sample) != -74)
        return 0;
    if (asteroid_roughtime_verify_response(request, request_length - 1U,
            request, request_length - 1U, nonce, server_key, 60U, &sample) != -22)
        return 0;
    OPENSSL_cleanse(nonce, sizeof(nonce));
    OPENSSL_cleanse(server_key, sizeof(server_key));
    OPENSSL_cleanse(request, sizeof(request));
    return 1;
}

static int certificate_policy_tests(void) {
    const unsigned char *root_cursor = ASTEROID_TEST_ROOT_DER;
    const unsigned char *leaf_cursor = ASTEROID_TEST_LEAF_DER;
    X509 *root = d2i_X509(NULL, &root_cursor, (long)ASTEROID_TEST_ROOT_DER_LEN);
    X509 *leaf = d2i_X509(NULL, &leaf_cursor, (long)ASTEROID_TEST_LEAF_DER_LEN);
    X509_STORE *store = X509_STORE_new();
    if (root == NULL || leaf == NULL || store == NULL) goto fail;
    if (X509_STORE_add_cert(store, root) != 1) goto fail;

    time_t valid_time = (time_t)ASTEROID_TEST_VALID_TIME;
    time_t expired_time = (time_t)ASTEROID_TEST_EXPIRED_TIME;

    /* SAN-only identity succeeds; the deliberately wrong CN is not used. */
    if (!verify_leaf(store, leaf, "asteroid.test", valid_time, 0UL)) goto fail;
    if (verify_leaf(store, leaf, "wrong.example", valid_time, 0UL)) goto fail;
    if (verify_leaf(store, leaf, "asteroid.test", expired_time, 0UL)) goto fail;
    if (verify_leaf(store, leaf, "asteroid.test", valid_time,
                    X509_V_FLAG_CRL_CHECK | X509_V_FLAG_CRL_CHECK_ALL))
        goto fail;

    X509_STORE *empty_store = X509_STORE_new();
    if (empty_store == NULL) goto fail;
    int missing_anchor_rejected =
        !verify_leaf(empty_store, leaf, "asteroid.test", valid_time, 0UL);
    X509_STORE_free(empty_store);
    if (!missing_anchor_rejected) goto fail;

    X509_STORE_free(store);
    X509_free(leaf);
    X509_free(root);
    return 1;

fail:
    X509_STORE_free(store);
    X509_free(leaf);
    X509_free(root);
    return 0;
}

void asteroid_main(void) {
    if (OPENSSL_init_crypto(OPENSSL_INIT_NO_LOAD_CONFIG, NULL) != 1)
        asteroid_exit(1);

    unsigned char kernel_seed[48];
    unsigned char random_output[32];
    int32_t kernel_random_result =
        asteroid_random_bytes(kernel_seed, (uint32_t)sizeof(kernel_seed));
    if (kernel_random_result != 0) {
        /* Distinct exit codes preserve the exact syscall error in QEMU logs. */
        asteroid_exit(kernel_random_result < 0
            ? 100U + (uint32_t)(-kernel_random_result) : 200U);
    }
    OPENSSL_cleanse(kernel_seed, sizeof(kernel_seed));
    if (!asteroid_openssl_install_rand_method() ||
        RAND_status() != 1 ||
        RAND_bytes(random_output, (int)sizeof(random_output)) != 1)
        asteroid_exit(3);
    OPENSSL_cleanse(random_output, sizeof(random_output));

    /* Wall-clock APIs must remain unavailable until authenticated time exists. */
    struct timeval wall_clock;
    if (time(NULL) != (time_t)-1 || gettimeofday(&wall_clock, NULL) != -1)
        asteroid_exit(4);
    struct timespec monotonic;
    if (clock_gettime(CLOCK_MONOTONIC, &monotonic) != 0)
        asteroid_exit(5);

    if (!certificate_policy_tests()) asteroid_exit(6);
    if (!mlkem_round_trip()) asteroid_exit(7);
    if (!roughtime_request_tests()) asteroid_exit(8);
    if (!trusted_time_snapshot_tests()) asteroid_exit(9);

    asteroid_exit(0);
}
