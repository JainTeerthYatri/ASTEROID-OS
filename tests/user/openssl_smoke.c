#include <asteroid/random.h>
#include <asteroid/openssl_rand.h>
#include <asteroid/roughtime.h>
#include <asteroid/trusted_time.h>
#include <asteroid/x509_verify.h>
#include <asteroid/tls_stream.h>
#include <asteroid/syscall.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/sha.h>
#include <openssl/rand.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>
#include <openssl/x509v3.h>
#include <openssl/objects.h>
#include <stdint.h>
#include <string.h>
#include <stddef.h>
#include <sys/time.h>
#include <time.h>
#include "openssl_test_certs.h"

static uint64_t asteroid_test_ticks(void) {
    register uint64_t number __asm__("rax") = ASTEROID_SYS_TICKS;
    __asm__ volatile ("int $0x80" : "+a"(number) : :
                      "memory", "rcx", "r11");
    return number;
}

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
    sample.server_count = 1U;
    memset(sample.server_key_id, 0xA5, sizeof(sample.server_key_id));
    if (asteroid_trusted_time_snapshot_accept(&snapshot, &sample,
            1000U, 60000U) != -22)
        return 0;
    sample.server_count = 3U;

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

    sample.midpoint_utc_seconds = 1900000000ULL;
    if (asteroid_trusted_time_snapshot_accept(&snapshot, &sample,
            1100U, 60000U) != 0 || snapshot.generation != 2U ||
        snapshot.utc_midpoint_seconds != 1900000001ULL)
        return 0;
    if (asteroid_trusted_time_snapshot_get(&snapshot, 1101U,
            10000U, &now) != 0 ||
        now.uncertainty_milliseconds != 5000U ||
        now.latest_utc_seconds != 1900000006ULL)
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

    asteroid_trusted_time_snapshot_t corrupted = snapshot;
    memset(corrupted.server_key_id, 0, sizeof(corrupted.server_key_id));
    if (asteroid_trusted_time_snapshot_get(&corrupted, 1200U,
            10000U, &now) != -11)
        return 0;

    corrupted = snapshot;
    corrupted.authenticated = 2U;
    if (asteroid_trusted_time_snapshot_accept(&corrupted, &sample,
            1200U, 60000U) != -22)
        return 0;

    corrupted = snapshot;
    corrupted.generation = UINT64_MAX;
    if (asteroid_trusted_time_snapshot_accept(&corrupted, &sample,
            1200U, 60000U) != -75)
        return 0;

    corrupted = snapshot;
    corrupted.source_count = 2U;
    if (asteroid_trusted_time_snapshot_get(&corrupted, 1200U,
            10000U, &now) != -11)
        return 0;
    return 1;
}

static int fill_roughtime_test_servers(asteroid_roughtime_server_t servers[3]) {
    if (servers == NULL) return 0;
    memset(servers, 0, sizeof(asteroid_roughtime_server_t) * 3U);
    for (size_t i = 0U; i < 3U; ++i) {
        unsigned char seed[32];
        memset(seed, (int)(0x31U + i), sizeof(seed));
        EVP_PKEY *root = EVP_PKEY_new_raw_private_key(
            EVP_PKEY_ED25519, NULL, seed, sizeof(seed));
        size_t public_length = sizeof(servers[i].public_key);
        int key_ok = root != NULL &&
            EVP_PKEY_get_raw_public_key(root, servers[i].public_key,
                                        &public_length) == 1 &&
            public_length == sizeof(servers[i].public_key);
        EVP_PKEY_free(root);
        OPENSSL_cleanse(seed, sizeof(seed));
        if (!key_ok) {
            OPENSSL_cleanse(servers, sizeof(asteroid_roughtime_server_t) * 3U);
            return 0;
        }
        servers[i].ipv4 = 0x0A000202U;
        servers[i].port = (uint16_t)(18101U + i);
        memset(servers[i].operator_id, (int)(0x70U + i),
               sizeof(servers[i].operator_id));
    }
    return 1;
}



static int openssl_cleanse_zeroing_tests(void) {
    unsigned char key_material[96];
    unsigned char nonzero = 0U;
    for (size_t i = 0U; i < sizeof(key_material); ++i)
        key_material[i] = (unsigned char)(i + 1U);
    OPENSSL_cleanse(key_material, sizeof(key_material));
    for (size_t i = 0U; i < sizeof(key_material); ++i)
        nonzero |= key_material[i];
    return nonzero == 0U;
}

static int tls_peer_policy_input_tests(
    X509_STORE *store, const asteroid_trusted_time_snapshot_t *snapshot) {
    SSL_CTX *context = SSL_CTX_new(TLS_client_method());
    SSL *ssl = context != NULL ? SSL_new(context) : NULL;
    char oversized_hostname[255];
    asteroid_tls_peer_policy_t policy = {
        store, snapshot, "asteroid.test", 10000U
    };
    int ok = 0;
    memset(oversized_hostname, 'a', sizeof(oversized_hostname) - 1U);
    oversized_hostname[sizeof(oversized_hostname) - 1U] = '\0';

    if (ssl == NULL ||
        asteroid_tls_stream_set_peer_policy(NULL, &policy) != -22 ||
        asteroid_tls_stream_set_peer_policy(ssl, NULL) != -22)
        goto cleanup;
    /* A Ring 3 BIO must never attach before authenticated peer policy. */
    if (asteroid_tls_stream_attach(NULL, 0x0A000202U, 18443U,
            43000U, 6000U) != -22 ||
        asteroid_tls_stream_attach(ssl, 0U, 18443U,
            43000U, 6000U) != -22 ||
        asteroid_tls_stream_attach(ssl, 0x0A000202U, 0U,
            43000U, 6000U) != -22 ||
        asteroid_tls_stream_attach(ssl, 0x0A000202U, 18443U,
            0U, 6000U) != -22 ||
        asteroid_tls_stream_attach(ssl, 0x0A000202U, 18443U,
            43000U, 0U) != -22 ||
        asteroid_tls_stream_attach(ssl, 0x0A000202U, 18443U,
            43000U, 6000U) != -22)
        goto cleanup;
    policy.trust_store = NULL;
    if (asteroid_tls_stream_set_peer_policy(ssl, &policy) != -22)
        goto cleanup;
    policy.trust_store = store;
    policy.trusted_time = NULL;
    if (asteroid_tls_stream_set_peer_policy(ssl, &policy) != -22)
        goto cleanup;
    policy.trusted_time = snapshot;
    policy.hostname = NULL;
    if (asteroid_tls_stream_set_peer_policy(ssl, &policy) != -22)
        goto cleanup;
    policy.hostname = "";
    if (asteroid_tls_stream_set_peer_policy(ssl, &policy) != -22)
        goto cleanup;
    policy.hostname = oversized_hostname;
    if (asteroid_tls_stream_set_peer_policy(ssl, &policy) != -22)
        goto cleanup;
    policy.hostname = "asteroid.test";
    policy.maximum_uncertainty_milliseconds = 0U;
    if (asteroid_tls_stream_set_peer_policy(ssl, &policy) != -22)
        goto cleanup;
    ok = 1;

cleanup:
    SSL_free(ssl);
    SSL_CTX_free(context);
    OPENSSL_cleanse(oversized_hostname, sizeof(oversized_hostname));
    return ok;
}

static int tls_connect_with_performance_bound(SSL *ssl) {
    uint64_t start = asteroid_test_ticks();
    int result = SSL_connect(ssl);
    uint64_t end = asteroid_test_ticks();
    /* Ten-second upper bound for the TLS 1.3 handshake on the QEMU target. */
    return result == 1 && end >= start && end - start <= 1000U;
}

static int tls_ring3_bio_e2e_tests(
    X509_STORE *store, const asteroid_trusted_time_snapshot_t *snapshot) {
    static const unsigned char payload[] = "ASTEROID TLS13 Ring3 BIO";
    unsigned char echoed[sizeof(payload)];
    SSL_CTX *context = SSL_CTX_new(TLS_client_method());
    SSL *ssl = NULL;
    int ok = 0;
    asteroid_tls_peer_policy_t policy = {
        store, snapshot, "asteroid.test", 10000U
    };

    if (context == NULL ||
        SSL_CTX_set_min_proto_version(context, TLS1_3_VERSION) != 1 ||
        SSL_CTX_set_max_proto_version(context, TLS1_3_VERSION) != 1)
        goto cleanup;
    ssl = SSL_new(context);
    if (ssl == NULL ||
        asteroid_tls_stream_set_peer_policy(ssl, &policy) != 0)
        goto cleanup;

    uint64_t start = asteroid_test_ticks();
    int32_t attached = -11;
    for (;;) {
        attached = asteroid_tls_stream_attach(
            ssl, 0x0A000202U, 18443U, 43000U, 6000U);
        if (attached == 0) break;
        if (attached != -11) goto cleanup;
        uint64_t now = asteroid_test_ticks();
        if (now < start || now - start >= 6000U) goto cleanup;
        __asm__ volatile ("pause");
    }
    if (attached != 0 || !tls_connect_with_performance_bound(ssl) ||
        strcmp(SSL_get_version(ssl), "TLSv1.3") != 0)
        goto cleanup;

    size_t sent = 0U;
    while (sent < sizeof(payload) - 1U) {
        int result = SSL_write(ssl, payload + sent,
                               (int)(sizeof(payload) - 1U - sent));
        if (result <= 0) goto cleanup;
        sent += (size_t)result;
    }

    size_t received = 0U;
    while (received < sizeof(payload) - 1U) {
        int result = SSL_read(ssl, echoed + received,
                              (int)(sizeof(payload) - 1U - received));
        if (result <= 0) goto cleanup;
        received += (size_t)result;
    }
    ok = CRYPTO_memcmp(payload, echoed, sizeof(payload) - 1U) == 0;

cleanup:
    OPENSSL_cleanse(echoed, sizeof(echoed));
    SSL_free(ssl);
    SSL_CTX_free(context);
    return ok;
}



static int tls_gnutls_ring3_bio_e2e_tests(
    X509_STORE *store, const asteroid_trusted_time_snapshot_t *snapshot) {
    static const unsigned char payload[] =
        "ASTEROID GnuTLS TLS13 Ring3 BIO\n";
    unsigned char echoed[sizeof(payload)];
    SSL_CTX *context = SSL_CTX_new(TLS_client_method());
    SSL *ssl = NULL;
    int ok = 0;
    asteroid_tls_peer_policy_t policy = {
        store, snapshot, "asteroid.test", 10000U
    };

    if (context == NULL ||
        SSL_CTX_set_min_proto_version(context, TLS1_3_VERSION) != 1 ||
        SSL_CTX_set_max_proto_version(context, TLS1_3_VERSION) != 1)
        goto cleanup;
    ssl = SSL_new(context);
    if (ssl == NULL ||
        asteroid_tls_stream_set_peer_policy(ssl, &policy) != 0)
        goto cleanup;

    uint64_t start = asteroid_test_ticks();
    int32_t attached = -11;
    for (;;) {
        attached = asteroid_tls_stream_attach(
            ssl, 0x0A000202U, 18445U, 43002U, 6000U);
        if (attached == 0) break;
        if (attached != -11) goto cleanup;
        uint64_t now = asteroid_test_ticks();
        if (now < start || now - start >= 6000U) goto cleanup;
        __asm__ volatile ("pause");
    }
    if (attached != 0 || !tls_connect_with_performance_bound(ssl) ||
        strcmp(SSL_get_version(ssl), "TLSv1.3") != 0 ||
        SSL_get_verify_result(ssl) != X509_V_OK)
        goto cleanup;

    size_t sent = 0U;
    while (sent < sizeof(payload) - 1U) {
        int result = SSL_write(ssl, payload + sent,
                               (int)(sizeof(payload) - 1U - sent));
        if (result <= 0) goto cleanup;
        sent += (size_t)result;
    }

    size_t received = 0U;
    while (received < sizeof(payload) - 1U) {
        int result = SSL_read(ssl, echoed + received,
                              (int)(sizeof(payload) - 1U - received));
        if (result <= 0) goto cleanup;
        received += (size_t)result;
    }
    if (CRYPTO_memcmp(payload, echoed, sizeof(payload) - 1U) != 0)
        goto cleanup;
    /* Send TLS close_notify so the GnuTLS echo peer can finish cleanly. */
    int shutdown_result = SSL_shutdown(ssl);
    ok = shutdown_result >= 0;

cleanup:
    OPENSSL_cleanse(echoed, sizeof(echoed));
    SSL_free(ssl);
    SSL_CTX_free(context);
    return ok;
}

static int tls_hybrid_ring3_bio_e2e_tests(
    X509_STORE *store, const asteroid_trusted_time_snapshot_t *snapshot) {
    static const unsigned char request[] = "ASTEROID HYBRID TLS13\n";
    static const unsigned char expected[] = "31SLT DIRBYH DIORETSA\n";
    unsigned char response[sizeof(expected)];
    SSL_CTX *context = SSL_CTX_new(TLS_client_method());
    SSL *ssl = NULL;
    int ok = 0;
    int failure_stage = 1;
    asteroid_tls_peer_policy_t policy = {
        store, snapshot, "asteroid.test", 10000U
    };

    if (context == NULL ||
        SSL_CTX_set_min_proto_version(context, TLS1_3_VERSION) != 1 ||
        SSL_CTX_set_max_proto_version(context, TLS1_3_VERSION) != 1 ||
        SSL_CTX_set1_groups_list(context, "X25519MLKEM768") != 1)
        goto cleanup;
    failure_stage = 2;
    ssl = SSL_new(context);
    if (ssl == NULL ||
        asteroid_tls_stream_set_peer_policy(ssl, &policy) != 0)
        goto cleanup;

    failure_stage = 3;
    uint64_t start = asteroid_test_ticks();
    int32_t attached = -11;
    for (;;) {
        attached = asteroid_tls_stream_attach(
            ssl, 0x0A000202U, 18444U, 43001U, 6000U);
        if (attached == 0) break;
        if (attached != -11) goto cleanup;
        uint64_t now = asteroid_test_ticks();
        if (now < start || now - start >= 6000U) goto cleanup;
        __asm__ volatile ("pause");
    }
    failure_stage = 4;
    if (attached != 0 || !tls_connect_with_performance_bound(ssl) ||
        strcmp(SSL_get_version(ssl), "TLSv1.3") != 0)
        goto cleanup;

    failure_stage = 5;
    const char *group_name = SSL_group_to_name(
        ssl, SSL_get_negotiated_group(ssl));
    if (group_name == NULL || strcmp(group_name, "X25519MLKEM768") != 0)
        goto cleanup;

    failure_stage = 6;
    size_t sent = 0U;
    while (sent < sizeof(request) - 1U) {
        int result = SSL_write(ssl, request + sent,
                               (int)(sizeof(request) - 1U - sent));
        if (result <= 0) goto cleanup;
        sent += (size_t)result;
    }

    failure_stage = 7;
    size_t received = 0U;
    while (received < sizeof(expected) - 1U) {
        int result = SSL_read(ssl, response + received,
                              (int)(sizeof(expected) - 1U - received));
        if (result <= 0) goto cleanup;
        received += (size_t)result;
    }
    failure_stage = 8;
    if (CRYPTO_memcmp(expected, response, sizeof(expected) - 1U) != 0)
        goto cleanup;

    /* The OpenSSL s_server -rev peer closes after its single reverse-echo
       exchange.  The hybrid TLS test validates negotiation and authenticated
       application data; do not write another application record after EOF. */
    ok = 1;

cleanup:
    OPENSSL_cleanse(response, sizeof(response));
    SSL_free(ssl);
    SSL_CTX_free(context);
    return ok ? 1 : failure_stage;
}


static EVP_PKEY *generate_mldsa65_key(void) {
    EVP_PKEY_CTX *context =
        EVP_PKEY_CTX_new_from_name(NULL, "ML-DSA-65", NULL);
    EVP_PKEY *key = NULL;
    if (context == NULL || EVP_PKEY_keygen_init(context) != 1 ||
        EVP_PKEY_generate(context, &key) != 1) {
        EVP_PKEY_free(key);
        key = NULL;
    }
    EVP_PKEY_CTX_free(context);
    return key;
}

static int add_mldsa_certificate_extension(
    X509 *certificate, X509 *issuer, int nid, const char *value) {
    X509V3_CTX context;
    X509V3_set_ctx(&context, issuer, certificate, NULL, NULL, 0);
    X509_EXTENSION *extension =
        X509V3_EXT_conf_nid(NULL, &context, nid, (char *)value);
    if (extension == NULL) return 0;
    int added = X509_add_ext(certificate, extension, -1);
    X509_EXTENSION_free(extension);
    return added == 1;
}

static int set_mldsa_certificate_name(X509_NAME *name, const char *common_name) {
    return name != NULL &&
        X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
            (const unsigned char *)common_name, -1, -1, 0) == 1;
}

static int mldsa65_certificate_authentication_tests(
    const asteroid_trusted_time_snapshot_t *snapshot) {
    EVP_PKEY *root_key = NULL;
    EVP_PKEY *leaf_key = NULL;
    X509 *root = NULL;
    X509 *leaf = NULL;
    X509_STORE *store = NULL;
    X509_STORE_CTX *verify = NULL;
    int ok = 0;

    if (snapshot == NULL || snapshot->authenticated != 1U ||
        snapshot->utc_midpoint_seconds <= 3600U ||
        snapshot->utc_midpoint_seconds > (uint64_t)INT64_MAX - 86400U)
        goto cleanup;

    root_key = generate_mldsa65_key();
    leaf_key = generate_mldsa65_key();
    root = X509_new();
    leaf = X509_new();
    store = X509_STORE_new();
    verify = X509_STORE_CTX_new();
    if (root_key == NULL || leaf_key == NULL || root == NULL ||
        leaf == NULL || store == NULL || verify == NULL)
        goto cleanup;

    X509_NAME *root_name = X509_get_subject_name(root);
    if (X509_set_version(root, 2L) != 1 ||
        ASN1_INTEGER_set(X509_get_serialNumber(root), 1L) != 1 ||
        ASN1_TIME_set(X509_getm_notBefore(root),
            (time_t)(snapshot->utc_midpoint_seconds - 3600U)) == NULL ||
        ASN1_TIME_set(X509_getm_notAfter(root),
            (time_t)(snapshot->utc_midpoint_seconds + 86400U)) == NULL ||
        X509_set_pubkey(root, root_key) != 1 ||
        !set_mldsa_certificate_name(root_name, "ASTEROID ML-DSA Test Root") ||
        X509_set_issuer_name(root, root_name) != 1 ||
        !add_mldsa_certificate_extension(root, root, NID_basic_constraints,
            "critical,CA:TRUE,pathlen:1") ||
        !add_mldsa_certificate_extension(root, root, NID_key_usage,
            "critical,keyCertSign,cRLSign") ||
        !add_mldsa_certificate_extension(root, root, NID_subject_key_identifier,
            "hash") ||
        !add_mldsa_certificate_extension(root, root, NID_authority_key_identifier,
            "keyid:always") ||
        X509_sign(root, root_key, NULL) <= 0 ||
        X509_verify(root, root_key) != 1)
        goto cleanup;

    X509_NAME *leaf_name = X509_get_subject_name(leaf);
    if (X509_set_version(leaf, 2L) != 1 ||
        ASN1_INTEGER_set(X509_get_serialNumber(leaf), 2L) != 1 ||
        ASN1_TIME_set(X509_getm_notBefore(leaf),
            (time_t)(snapshot->utc_midpoint_seconds - 1800U)) == NULL ||
        ASN1_TIME_set(X509_getm_notAfter(leaf),
            (time_t)(snapshot->utc_midpoint_seconds + 43200U)) == NULL ||
        X509_set_pubkey(leaf, leaf_key) != 1 ||
        !set_mldsa_certificate_name(leaf_name, "wrong.example") ||
        X509_set_issuer_name(leaf, root_name) != 1 ||
        !add_mldsa_certificate_extension(leaf, root, NID_basic_constraints,
            "critical,CA:FALSE") ||
        !add_mldsa_certificate_extension(leaf, root, NID_key_usage,
            "critical,digitalSignature") ||
        !add_mldsa_certificate_extension(leaf, root, NID_ext_key_usage,
            "serverAuth") ||
        !add_mldsa_certificate_extension(leaf, root, NID_subject_alt_name,
            "DNS:asteroid.test") ||
        !add_mldsa_certificate_extension(leaf, root, NID_subject_key_identifier,
            "hash") ||
        !add_mldsa_certificate_extension(leaf, root, NID_authority_key_identifier,
            "keyid,issuer") ||
        X509_sign(leaf, root_key, NULL) <= 0 ||
        X509_verify(leaf, root_key) != 1 ||
        X509_verify(leaf, leaf_key) == 1 ||
        X509_STORE_add_cert(store, root) != 1 ||
        X509_STORE_CTX_init(verify, store, leaf, NULL) != 1)
        goto cleanup;

    X509_VERIFY_PARAM *parameters = X509_STORE_CTX_get0_param(verify);
    if (parameters == NULL ||
        X509_VERIFY_PARAM_set_purpose(parameters, X509_PURPOSE_SSL_SERVER) != 1 ||
        X509_VERIFY_PARAM_set_flags(parameters, X509_V_FLAG_X509_STRICT) != 1 ||
        X509_VERIFY_PARAM_set1_host(parameters, "asteroid.test", 0U) != 1)
        goto cleanup;
    X509_VERIFY_PARAM_set_hostflags(parameters,
                                    X509_CHECK_FLAG_NEVER_CHECK_SUBJECT);
    X509_VERIFY_PARAM_set_auth_level(parameters, 2);
    X509_VERIFY_PARAM_set_time(parameters,
                               (time_t)snapshot->utc_midpoint_seconds);
    if (X509_verify_cert(verify) != 1)
        goto cleanup;

    /* X509_STORE_CTX is single-use after X509_verify_cert(). Reinitialize
       before the negative hostname case so it tests identity, not context state. */
    X509_STORE_CTX_free(verify);
    verify = X509_STORE_CTX_new();
    if (verify == NULL ||
        X509_STORE_CTX_init(verify, store, leaf, NULL) != 1)
        goto cleanup;
    parameters = X509_STORE_CTX_get0_param(verify);
    if (parameters == NULL ||
        X509_VERIFY_PARAM_set_purpose(parameters, X509_PURPOSE_SSL_SERVER) != 1 ||
        X509_VERIFY_PARAM_set_flags(parameters, X509_V_FLAG_X509_STRICT) != 1 ||
        X509_VERIFY_PARAM_set1_host(parameters, "wrong.example", 0U) != 1)
        goto cleanup;
    X509_VERIFY_PARAM_set_hostflags(parameters,
                                    X509_CHECK_FLAG_NEVER_CHECK_SUBJECT);
    X509_VERIFY_PARAM_set_auth_level(parameters, 2);
    X509_VERIFY_PARAM_set_time(parameters,
                               (time_t)snapshot->utc_midpoint_seconds);
    if (X509_verify_cert(verify) == 1)
        goto cleanup;
    ok = 1;

cleanup:
    X509_STORE_CTX_free(verify);
    X509_STORE_free(store);
    X509_free(leaf);
    X509_free(root);
    EVP_PKEY_free(leaf_key);
    EVP_PKEY_free(root_key);
    return ok;
}

static int trusted_x509_policy_tests(void) {
    const unsigned char *root_cursor = ASTEROID_TEST_ROOT_DER;
    const unsigned char *leaf_cursor = ASTEROID_TEST_LEAF_DER;
    const unsigned char *crl_cursor = ASTEROID_TEST_ROOT_CRL_DER;
    X509 *root = d2i_X509(NULL, &root_cursor, (long)ASTEROID_TEST_ROOT_DER_LEN);
    X509 *leaf = d2i_X509(NULL, &leaf_cursor, (long)ASTEROID_TEST_LEAF_DER_LEN);
    X509_CRL *crl = d2i_X509_CRL(NULL, &crl_cursor,
                                (long)ASTEROID_TEST_ROOT_CRL_DER_LEN);
    X509_STORE *store = X509_STORE_new();
    X509_STORE *without_crl = X509_STORE_new();
    asteroid_trusted_time_snapshot_t snapshot = {0};
    asteroid_roughtime_server_t servers[3] = {{0}};
    asteroid_roughtime_backoff_t backoff = {0};
    asteroid_roughtime_sample_t sample = {0};
    int ok = 0;
    int failure_stage = 1;

    if (root == NULL || leaf == NULL || crl == NULL ||
        store == NULL || without_crl == NULL)
        goto cleanup;
    if (X509_STORE_add_cert(store, root) != 1 ||
        X509_STORE_add_crl(store, crl) != 1 ||
        X509_STORE_set_flags(store,
            X509_V_FLAG_CRL_CHECK | X509_V_FLAG_CRL_CHECK_ALL) != 1 ||
        X509_STORE_add_cert(without_crl, root) != 1)
        goto cleanup;

    failure_stage = 2;
    if (!fill_roughtime_test_servers(servers) ||
        asteroid_roughtime_measurement_tcp(42100U, servers, 3U,
            100U, 10U, &backoff, &sample) != 0 ||
        sample.server_count != 3U || sample.radius_seconds == 0U ||
        sample.radius_seconds > 10U)
        goto cleanup;
    failure_stage = 3;
    uint64_t current_ticks = asteroid_test_ticks();
    if (asteroid_trusted_time_snapshot_accept(&snapshot, &sample,
            current_ticks, 60000U) != 0)
        goto cleanup;

    failure_stage = 4;
    if (asteroid_x509_verify_server(store, leaf, NULL, "asteroid.test",
            &snapshot, 10000U) != 0)
        goto cleanup;

    /* Direct X.509 entry-point validation must reject malformed policy input. */
    char oversized_x509_hostname[255];
    memset(oversized_x509_hostname, 'a', sizeof(oversized_x509_hostname) - 1U);
    oversized_x509_hostname[sizeof(oversized_x509_hostname) - 1U] = '\0';
    if (asteroid_x509_verify_server(NULL, leaf, NULL, "asteroid.test",
            &snapshot, 10000U) != -22 ||
        asteroid_x509_verify_server(store, NULL, NULL, "asteroid.test",
            &snapshot, 10000U) != -22 ||
        asteroid_x509_verify_server(store, leaf, NULL, NULL,
            &snapshot, 10000U) != -22 ||
        asteroid_x509_verify_server(store, leaf, NULL, "",
            &snapshot, 10000U) != -22 ||
        asteroid_x509_verify_server(store, leaf, NULL, oversized_x509_hostname,
            &snapshot, 10000U) != -22 ||
        asteroid_x509_verify_server(store, leaf, NULL, "asteroid.test",
            NULL, 10000U) != -22 ||
        asteroid_x509_verify_server(store, leaf, NULL, "asteroid.test",
            &snapshot, 0U) != -22) {
        OPENSSL_cleanse(oversized_x509_hostname, sizeof(oversized_x509_hostname));
        goto cleanup;
    }
    OPENSSL_cleanse(oversized_x509_hostname, sizeof(oversized_x509_hostname));
    failure_stage = 10;
    if (!mldsa65_certificate_authentication_tests(&snapshot))
        goto cleanup;
    failure_stage = 12;
    if (!tls_peer_policy_input_tests(store, &snapshot))
        goto cleanup;
    failure_stage = 5;
    if (!tls_ring3_bio_e2e_tests(store, &snapshot))
        goto cleanup;
    failure_stage = 6;
    int hybrid_result = tls_hybrid_ring3_bio_e2e_tests(store, &snapshot);
    if (hybrid_result != 1) {
        failure_stage = 20 + hybrid_result;
        goto cleanup;
    }
    failure_stage = 11;
    if (!tls_gnutls_ring3_bio_e2e_tests(store, &snapshot))
        goto cleanup;
    failure_stage = 7;
    if (asteroid_x509_verify_server(store, leaf, NULL, "wrong.example",
            &snapshot, 10000U) != -13)
        goto cleanup;
    /* A missing CRL must fail closed even with a valid chain and time. */
    failure_stage = 8;
    if (asteroid_x509_verify_server(without_crl, leaf, NULL, "asteroid.test",
            &snapshot, 10000U) != -13)
        goto cleanup;

    failure_stage = 9;
    asteroid_trusted_time_snapshot_t expired_snapshot = {0};
    asteroid_roughtime_sample_t expired_sample = sample;
    expired_sample.midpoint_utc_seconds = (uint64_t)ASTEROID_TEST_EXPIRED_TIME;
    if (asteroid_trusted_time_snapshot_accept(&expired_snapshot, &expired_sample,
            current_ticks, 60000U) != 0 ||
        asteroid_x509_verify_server(store, leaf, NULL, "asteroid.test",
            &expired_snapshot, 10000U) != -13)
        goto cleanup;

    ok = 1;
cleanup:
    OPENSSL_cleanse(servers, sizeof(servers));
    OPENSSL_cleanse(&backoff, sizeof(backoff));
    OPENSSL_cleanse(&sample, sizeof(sample));
    X509_STORE_free(without_crl);
    X509_STORE_free(store);
    X509_CRL_free(crl);
    X509_free(leaf);
    X509_free(root);
    return ok ? 1 : failure_stage;
}

static void rt_test_write_le32(unsigned char *p, uint32_t value) {
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
    p[2] = (unsigned char)(value >> 16);
    p[3] = (unsigned char)(value >> 24);
}

static void rt_test_write_le64(unsigned char *p, uint64_t value) {
    rt_test_write_le32(p, (uint32_t)value);
    rt_test_write_le32(p + 4U, (uint32_t)(value >> 32));
}

static size_t rt_test_map(unsigned char *output, const uint32_t *tags,
                          const unsigned char *const *values,
                          const size_t *lengths, size_t count) {
    if (output == NULL || tags == NULL || values == NULL ||
        lengths == NULL || count == 0U || count > 8U)
        return 0U;
    size_t header_length = count * 8U;
    size_t value_length = 0U;
    for (size_t i = 0U; i < count; ++i) {
        if (lengths[i] > 1024U - header_length - value_length)
            return 0U;
        value_length += lengths[i];
    }
    memset(output, 0, header_length + value_length);
    rt_test_write_le32(output, (uint32_t)count);
    size_t offset = 0U;
    for (size_t i = 0U; i < count; ++i) {
        if (i != 0U)
            rt_test_write_le32(output + 4U + (i - 1U) * 4U,
                               (uint32_t)offset);
        rt_test_write_le32(output + 4U + (count - 1U) * 4U + i * 4U,
                           tags[i]);
        if (lengths[i] != 0U) {
            if (values[i] == NULL) return 0U;
            memcpy(output + header_length + offset, values[i], lengths[i]);
        }
        offset += lengths[i];
    }
    return header_length + value_length;
}

static int rt_test_hash32(const unsigned char *input, size_t input_length,
                          unsigned char output[32]) {
    unsigned char digest[SHA512_DIGEST_LENGTH];
    unsigned int digest_length = 0U;
    int ok = EVP_Digest(input, input_length, digest, &digest_length,
                        EVP_sha512(), NULL) == 1 &&
             digest_length == SHA512_DIGEST_LENGTH;
    if (ok) memcpy(output, digest, 32U);
    OPENSSL_cleanse(digest, sizeof(digest));
    return ok;
}

static int rt_test_sign(EVP_PKEY *key, const char *context,
                        size_t context_length, const unsigned char *value,
                        size_t value_length, unsigned char signature[64]) {
    unsigned char message[ASTEROID_ROUGHTIME_PACKET_BYTES + 64U];
    if (key == NULL || context == NULL ||
        context_length > sizeof(message) ||
        value_length > sizeof(message) - context_length)
        return 0;
    memcpy(message, context, context_length);
    if (value_length != 0U) memcpy(message + context_length, value, value_length);
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    size_t signature_length = 64U;
    int ok = ctx != NULL &&
        EVP_DigestSignInit(ctx, NULL, NULL, NULL, key) == 1 &&
        EVP_DigestSign(ctx, signature, &signature_length, message,
                       context_length + value_length) == 1 &&
        signature_length == 64U;
    EVP_MD_CTX_free(ctx);
    OPENSSL_cleanse(message, context_length + value_length);
    return ok;
}

static int rt_test_build_response(
    const unsigned char *request, size_t request_length,
    const unsigned char nonce[32], EVP_PKEY *root_key,
    EVP_PKEY *delegated_key, unsigned char *response,
    size_t response_capacity, size_t *response_length) {
    static const char response_context[] =
        "Roughtime v1 response signature";
    static const char delegation_context[] =
        "Roughtime v1 delegation signature";
    unsigned char root_public[32], delegated_public[32];
    size_t root_public_length = sizeof(root_public);
    size_t delegated_public_length = sizeof(delegated_public);
    unsigned char leaf_input[1U + ASTEROID_ROUGHTIME_PACKET_BYTES];
    unsigned char root_hash[32];
    unsigned char ver[4], radi[4], midp[8], versions[4];
    unsigned char mint[8], maxt[8], type[4], index[4];
    unsigned char srep[256], dele[128], cert[256], top[512];
    unsigned char delegation_signature[64], response_signature[64];
    size_t srep_length = 0U, dele_length = 0U, cert_length = 0U;
    size_t top_length = 0U;
    if (request == NULL || request_length > ASTEROID_ROUGHTIME_PACKET_BYTES ||
        nonce == NULL || root_key == NULL || delegated_key == NULL ||
        response == NULL || response_length == NULL ||
        EVP_PKEY_get_raw_public_key(root_key, root_public,
                                    &root_public_length) != 1 ||
        root_public_length != sizeof(root_public) ||
        EVP_PKEY_get_raw_public_key(delegated_key, delegated_public,
                                    &delegated_public_length) != 1 ||
        delegated_public_length != sizeof(delegated_public))
        return 0;

    leaf_input[0] = 0U;
    memcpy(leaf_input + 1U, request, request_length);
    if (!rt_test_hash32(leaf_input, request_length + 1U, root_hash))
        return 0;

    rt_test_write_le32(ver, 1U);
    rt_test_write_le32(radi, 3U);
    rt_test_write_le64(midp, 1900000000ULL);
    rt_test_write_le32(versions, 1U);
    const uint32_t srep_tags[5] = {
        0x00524556U, 0x49444152U, 0x5044494DU, 0x53524556U, 0x544F4F52U
    };
    const unsigned char *srep_values[5] = {
        ver, radi, midp, versions, root_hash
    };
    const size_t srep_sizes[5] = {4U, 4U, 8U, 4U, 32U};
    srep_length = rt_test_map(srep, srep_tags, srep_values,
                              srep_sizes, 5U);
    if (srep_length == 0U ||
        !rt_test_sign(delegated_key, response_context,
            sizeof(response_context), srep, srep_length, response_signature))
        return 0;

    memcpy(mint, midp, sizeof(mint));
    memcpy(maxt, midp, sizeof(maxt));
    rt_test_write_le64(mint, 1899999900ULL);
    rt_test_write_le64(maxt, 1900000100ULL);
    const uint32_t dele_tags[3] = {
        0x4B425550U, 0x544E494DU, 0x5458414DU
    };
    const unsigned char *dele_values[3] = {
        delegated_public, mint, maxt
    };
    const size_t dele_sizes[3] = {32U, 8U, 8U};
    dele_length = rt_test_map(dele, dele_tags, dele_values, dele_sizes, 3U);
    if (dele_length == 0U ||
        !rt_test_sign(root_key, delegation_context, sizeof(delegation_context),
                      dele, dele_length, delegation_signature))
        return 0;

    const uint32_t cert_tags[2] = {0x00474953U, 0x454C4544U};
    const unsigned char *cert_values[2] = {delegation_signature, dele};
    const size_t cert_sizes[2] = {64U, dele_length};
    cert_length = rt_test_map(cert, cert_tags, cert_values, cert_sizes, 2U);
    if (cert_length == 0U) return 0;

    rt_test_write_le32(type, 1U);
    rt_test_write_le32(index, 0U);
    const unsigned char empty_path = 0U;
    const uint32_t top_tags[7] = {
        0x00474953U, 0x434E4F4EU, 0x45505954U, 0x48544150U,
        0x50455253U, 0x54524543U, 0x58444E49U
    };
    const unsigned char *top_values[7] = {
        response_signature, nonce, type, &empty_path, srep, cert, index
    };
    const size_t top_sizes[7] = {
        64U, 32U, 4U, 0U, srep_length, cert_length, 4U
    };
    top_length = rt_test_map(top, top_tags, top_values, top_sizes, 7U);
    if (top_length == 0U || top_length + 12U > response_capacity)
        return 0;
    memcpy(response, "ROUGHTIM", 8U);
    rt_test_write_le32(response + 8U, (uint32_t)top_length);
    memcpy(response + 12U, top, top_length);
    *response_length = top_length + 12U;

    OPENSSL_cleanse(root_public, sizeof(root_public));
    OPENSSL_cleanse(delegated_public, sizeof(delegated_public));
    OPENSSL_cleanse(leaf_input, sizeof(leaf_input));
    OPENSSL_cleanse(root_hash, sizeof(root_hash));
    OPENSSL_cleanse(delegation_signature, sizeof(delegation_signature));
    OPENSSL_cleanse(response_signature, sizeof(response_signature));
    return 1;
}

static int roughtime_consensus_tests(void) {
    asteroid_roughtime_server_t servers[3] = {{0}};
    asteroid_roughtime_sample_t measurements[6] = {{0}}, combined = {0};
    const size_t server_order[3] = {2U,0U,1U};
    const uint64_t midpoints[6] = {1900000000ULL,1900000001ULL,1900000002ULL,
                                   1900000001ULL,1900000002ULL,1900000003ULL};
    for (size_t i=0U;i<3U;++i) {
        servers[i].ipv4=0xC0A80111U+(uint32_t)i; servers[i].port=5319U;
        memset(servers[i].public_key,(int)(0x20U+i),32U);
        memset(servers[i].operator_id,(int)(0x40U+i),32U);
    }
    for (size_t i=0U;i<6U;++i) {
        size_t server_index=server_order[i%3U];
        uint8_t key_input[33], digest[SHA512_DIGEST_LENGTH];
        unsigned int digest_length=0U; key_input[0]=0xFFU;
        memcpy(key_input+1U,servers[server_index].public_key,32U);
        if (EVP_Digest(key_input,sizeof(key_input),digest,&digest_length,EVP_sha512(),NULL)!=1 || digest_length!=SHA512_DIGEST_LENGTH) return 0;
        memcpy(measurements[i].server_key_id,digest,32U);
        OPENSSL_cleanse(digest,sizeof(digest));
        measurements[i].midpoint_utc_seconds=midpoints[i];
        measurements[i].radius_seconds=2U; measurements[i].server_count=1U;
    }
    if (asteroid_roughtime_consensus(measurements,6U,servers,3U,server_order,10U,&combined)!=0 ||
        combined.midpoint_utc_seconds!=1900000001ULL ||
        combined.radius_seconds!=4U || combined.server_count!=3U) return 0;
    if (asteroid_roughtime_consensus(measurements,5U,servers,3U,server_order,10U,&combined)!=-22)
        return 0;
    measurements[0].server_key_id[0] ^= 1U;
    if (asteroid_roughtime_consensus(measurements,6U,servers,3U,server_order,10U,&combined)!=-13) return 0;
    measurements[0].server_key_id[0] ^= 1U;
    if (asteroid_roughtime_consensus(measurements,6U,servers,3U,server_order,1U,&combined)!=-34)
        return 0;
    measurements[0].midpoint_utc_seconds=1900000100ULL;
    measurements[1].midpoint_utc_seconds=1900000000ULL;
    if (asteroid_roughtime_consensus(measurements,6U,servers,3U,server_order,120U,&combined)!=-34)
        return 0;
    /* Reverse the disjoint pair: overlap validation must be symmetric. */
    measurements[0].midpoint_utc_seconds=1900000000ULL;
    measurements[1].midpoint_utc_seconds=1900000100ULL;
    if (asteroid_roughtime_consensus(measurements,6U,servers,3U,server_order,120U,&combined)!=-34)
        return 0;
    measurements[0].midpoint_utc_seconds=1900000000ULL;
    measurements[1].midpoint_utc_seconds=1900000001ULL;
    measurements[2].radius_seconds=0U;
    if (asteroid_roughtime_consensus(measurements,6U,servers,3U,server_order,10U,&combined)!=-74)
        return 0;
    return 1;
}


static int roughtime_tcp_quorum_e2e_tests(void) {
    asteroid_roughtime_server_t servers[3] = {{0}};
    asteroid_roughtime_backoff_t backoff = {0};
    asteroid_roughtime_sample_t sample = {0};
    if (!fill_roughtime_test_servers(servers)) return -1;
    asteroid_roughtime_sample_t probe_sample = {0};
    int32_t probe_result = asteroid_roughtime_query_tcp(
        41999U, servers[0].ipv4, servers[0].port, servers[0].public_key,
        100U, 10U, &probe_sample);
    OPENSSL_cleanse(&probe_sample, sizeof(probe_sample));
    if (probe_result != 0) return probe_result;
    int32_t result = asteroid_roughtime_measurement_tcp(
        42000U, servers, 3U, 100U, 10U, &backoff, &sample);
    if (result != 0) return result;
    int valid = sample.server_count == 3U &&
        sample.midpoint_utc_seconds != 0U &&
        sample.radius_seconds != 0U && sample.radius_seconds <= 10U;
    OPENSSL_cleanse(servers, sizeof(servers));
    OPENSSL_cleanse(&backoff, sizeof(backoff));
    OPENSSL_cleanse(&sample, sizeof(sample));
    return valid ? 1 : -2;
}

static int roughtime_measurement_policy_tests(void) {
    asteroid_roughtime_server_t servers[3] = {{0}};
    asteroid_roughtime_backoff_t backoff = {0};
    asteroid_roughtime_sample_t sample = {0};
    if (asteroid_roughtime_measurement_tcp(40000U, servers, 2U,
            100U, 60U, &backoff, &sample) != -22)
        return 0;
    for (size_t i = 0U; i < 3U; ++i) {
        servers[i].ipv4 = 0xC0A80111U + (uint32_t)i;
        servers[i].port = 5319U;
        memset(servers[i].public_key, (int)(0x20U + i),
               sizeof(servers[i].public_key));
        memset(servers[i].operator_id, (int)(0x40U + i),
               sizeof(servers[i].operator_id));
    }
    /* Distinct keys operated by the same configured party do not form quorum. */
    memcpy(servers[2].operator_id, servers[0].operator_id,
           sizeof(servers[2].operator_id));
    if (asteroid_roughtime_measurement_tcp(40000U, servers, 3U,
            100U, 60U, &backoff, &sample) != -22)
        return 0;
    memcpy(servers[2].operator_id, servers[1].operator_id,
           sizeof(servers[2].operator_id));
    if (asteroid_roughtime_measurement_tcp(40000U, servers, 3U,
            100U, 60U, &backoff, &sample) != -22)
        return 0;
    memset(servers[2].operator_id, 0x42, sizeof(servers[2].operator_id));
    servers[2].ipv4 = servers[0].ipv4;
    servers[2].port = servers[0].port;
    if (asteroid_roughtime_measurement_tcp(40000U, servers, 3U,
            100U, 60U, &backoff, &sample) != -22)
        return 0;
    return 1;
}

static int roughtime_request_tests(void) {
    unsigned char nonce[ASTEROID_ROUGHTIME_NONCE_BYTES];
    unsigned char root_seed[32], delegated_seed[32];
    unsigned char server_key[ASTEROID_ROUGHTIME_PUBLIC_KEY_BYTES];
    unsigned char request[ASTEROID_ROUGHTIME_PACKET_BYTES];
    unsigned char response[ASTEROID_ROUGHTIME_PACKET_BYTES];
    asteroid_roughtime_sample_t sample;
    size_t request_length = 0U, response_length = 0U;
    size_t server_key_length = sizeof(server_key);
    int failure_stage = 1;
    memset(root_seed, 0x11, sizeof(root_seed));
    memset(delegated_seed, 0x22, sizeof(delegated_seed));
    EVP_PKEY *root_key = EVP_PKEY_new_raw_private_key(
        EVP_PKEY_ED25519, NULL, root_seed, sizeof(root_seed));
    EVP_PKEY *delegated_key = EVP_PKEY_new_raw_private_key(
        EVP_PKEY_ED25519, NULL, delegated_seed, sizeof(delegated_seed));
    if (root_key == NULL || delegated_key == NULL ||
        EVP_PKEY_get_raw_public_key(root_key, server_key,
                                    &server_key_length) != 1 ||
        server_key_length != sizeof(server_key) ||
        asteroid_random_bytes(nonce, sizeof(nonce)) != 0 ||
        asteroid_roughtime_build_request(nonce, server_key, request,
            sizeof(request), &request_length) != 0 ||
        request_length != ASTEROID_ROUGHTIME_PACKET_BYTES ||
        memcmp(request, "ROUGHTIM", 8U) != 0 ||
        !rt_test_build_response(request, request_length, nonce, root_key,
            delegated_key, response, sizeof(response), &response_length))
        goto fail;

    failure_stage = 2;
    if (asteroid_roughtime_verify_response(request, request_length,
            response, response_length, nonce, server_key, 60U, &sample) != 0 ||
        sample.midpoint_utc_seconds != 1900000000ULL ||
        sample.radius_seconds != 3U || sample.server_count != 1U)
        goto fail;
    failure_stage = 3;
    if (asteroid_roughtime_query_tcp(0U, 0U, 0U, server_key,
            1U, 60U, &sample) != -22)
        goto fail;
    failure_stage = 4;
    if (asteroid_roughtime_verify_response(request, request_length,
            response, response_length, nonce, server_key, 2U, &sample) != -74)
        goto fail;

    /* A valid response cannot be replayed against a different nonce. */
    failure_stage = 5;
    response[12U + 56U + 64U] ^= 1U;
    if (asteroid_roughtime_verify_response(request, request_length,
            response, response_length, nonce, server_key, 60U, &sample) != -74)
        goto fail;
    response[12U + 56U + 64U] ^= 1U;

    /* Corrupting either signature must be rejected, not downgraded. */
    failure_stage = 6;
    response[12U + 56U] ^= 1U;
    if (asteroid_roughtime_verify_response(request, request_length,
            response, response_length, nonce, server_key, 60U, &sample) != -13)
        goto fail;
    response[12U + 56U] ^= 1U;
    failure_stage = 7;
    response[12U + 56U + 192U + 16U] ^= 1U;
    if (asteroid_roughtime_verify_response(request, request_length,
            response, response_length, nonce, server_key, 60U, &sample) != -13)
        goto fail;
    response[12U + 56U + 192U + 16U] ^= 1U;

    failure_stage = 8;
    if (asteroid_roughtime_verify_response(request, request_length - 1U,
            response, response_length, nonce, server_key, 60U, &sample) != -22)
        goto fail;

    EVP_PKEY_free(root_key);
    EVP_PKEY_free(delegated_key);
    OPENSSL_cleanse(nonce, sizeof(nonce));
    OPENSSL_cleanse(root_seed, sizeof(root_seed));
    OPENSSL_cleanse(delegated_seed, sizeof(delegated_seed));
    OPENSSL_cleanse(server_key, sizeof(server_key));
    OPENSSL_cleanse(request, sizeof(request));
    OPENSSL_cleanse(response, sizeof(response));
    return 1;

fail:
    EVP_PKEY_free(root_key);
    EVP_PKEY_free(delegated_key);
    OPENSSL_cleanse(nonce, sizeof(nonce));
    OPENSSL_cleanse(root_seed, sizeof(root_seed));
    OPENSSL_cleanse(delegated_seed, sizeof(delegated_seed));
    OPENSSL_cleanse(server_key, sizeof(server_key));
    OPENSSL_cleanse(request, sizeof(request));
    OPENSSL_cleanse(response, sizeof(response));
    return failure_stage;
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
    if (!openssl_cleanse_zeroing_tests())
        asteroid_exit(12U);

    /* Wall-clock APIs must remain unavailable until authenticated time exists. */
    struct timeval wall_clock;
    if (time(NULL) != (time_t)-1 || gettimeofday(&wall_clock, NULL) != -1)
        asteroid_exit(4);
    struct timespec monotonic;
    if (clock_gettime(CLOCK_MONOTONIC, &monotonic) != 0)
        asteroid_exit(5);

    if (!certificate_policy_tests()) asteroid_exit(6);
    int trusted_x509_result = trusted_x509_policy_tests();
    if (trusted_x509_result != 1)
        asteroid_exit(10U + (uint32_t)trusted_x509_result);
    if (!mlkem_round_trip()) asteroid_exit(7);
    int roughtime_result = roughtime_request_tests();
    if (roughtime_result != 1) asteroid_exit(20U + (uint32_t)roughtime_result);
    if (!trusted_time_snapshot_tests()) asteroid_exit(9);
    if (!roughtime_consensus_tests()) asteroid_exit(11);
    if (!roughtime_measurement_policy_tests()) asteroid_exit(10);
    int tcp_quorum_result = roughtime_tcp_quorum_e2e_tests();
    if (tcp_quorum_result != 1) asteroid_exit(tcp_quorum_result < 0
        ? 100U + (uint32_t)(-tcp_quorum_result)
        : 200U + (uint32_t)tcp_quorum_result);

    asteroid_exit(0);
}
