#include <stddef.h>
#include <time.h>
#include <asteroid/openssl_rand.h>
#include <asteroid/roughtime.h>
#include <asteroid/trusted_time.h>
#include <asteroid/x509_verify.h>
#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>
#include <openssl/x509_vfy.h>

static int asteroid_bio_create(BIO *bio) { (void)bio; return 1; }
static int asteroid_bio_destroy(BIO *bio) { (void)bio; return 1; }
static int asteroid_bio_read(BIO *bio, char *out, size_t length,
                             size_t *readbytes) {
    (void)bio; (void)out; (void)length; if (readbytes) *readbytes = 0U; return 0;
}
static int asteroid_bio_write(BIO *bio, const char *in, size_t length,
                              size_t *written) {
    (void)bio; (void)in; (void)length; if (written) *written = 0U; return 0;
}
static long asteroid_bio_ctrl(BIO *bio, int command, long number, void *pointer) {
    (void)bio; (void)command; (void)number; (void)pointer; return 0;
}

/* Link-only probe: this function is never executed. It forces the static
   archives to expose the platform symbols required by the intended adapters. */
int asteroid_openssl_link_probe(void) {
    unsigned char random_bytes[32] = {0};
    unsigned char nonce[32] = {0};
    unsigned char server_key[32] = {0};
    unsigned char roughtime_packet[ASTEROID_ROUGHTIME_PACKET_BYTES] = {0};
    size_t roughtime_length = 0U;
    asteroid_roughtime_sample_t roughtime_sample = {0};
    asteroid_roughtime_backoff_t roughtime_backoff = {0};
    asteroid_roughtime_server_t roughtime_servers[3] = {{0}};
    asteroid_trusted_time_snapshot_t time_snapshot = {0};
    asteroid_trusted_time_now_t trusted_now;
    (void)asteroid_openssl_install_rand_method();
    (void)asteroid_trusted_time_snapshot_accept(&time_snapshot,
        &roughtime_sample, 100U, 10000U);
    (void)asteroid_trusted_time_snapshot_get(&time_snapshot, 101U,
        UINT64_MAX, &trusted_now);
    (void)asteroid_x509_verify_server(NULL, NULL, NULL, "",
        &time_snapshot, 10000U);
    (void)asteroid_roughtime_build_request(nonce, server_key,
        roughtime_packet, sizeof(roughtime_packet), &roughtime_length);
    (void)asteroid_roughtime_verify_response(roughtime_packet,
        roughtime_length, roughtime_packet, roughtime_length, nonce,
        server_key, 60U, &roughtime_sample);
    (void)asteroid_roughtime_query_tcp(40000U, 0xC0000201U, 2002U,
        server_key, 1000U, 60U, &roughtime_sample);
    (void)asteroid_roughtime_measurement_tcp(40000U, roughtime_servers,
        3U, 1000U, 60U, &roughtime_backoff, &roughtime_sample);
    SSL_CTX *context = SSL_CTX_new(TLS_client_method());
    if (context == NULL) return 1;

    (void)SSL_CTX_set1_groups_list(context, "X25519MLKEM768");
    SSL_CTX_set_verify(context, SSL_VERIFY_PEER, NULL);
    X509_VERIFY_PARAM *verify = SSL_CTX_get0_param(context);
    X509_VERIFY_PARAM_set_time(verify, (time_t)1);

    BIO_METHOD *method = BIO_meth_new(BIO_TYPE_SOURCE_SINK, "ASTEROID stream");
    if (method != NULL) {
        (void)BIO_meth_set_create(method, asteroid_bio_create);
        (void)BIO_meth_set_destroy(method, asteroid_bio_destroy);
        (void)BIO_meth_set_read_ex(method, asteroid_bio_read);
        (void)BIO_meth_set_write_ex(method, asteroid_bio_write);
        (void)BIO_meth_set_ctrl(method, asteroid_bio_ctrl);
        BIO *bio = BIO_new(method);
        SSL *ssl = SSL_new(context);
        if (ssl != NULL && bio != NULL) {
            SSL_set_bio(ssl, bio, bio);
            (void)SSL_connect(ssl);
            (void)SSL_write(ssl, random_bytes, sizeof(random_bytes));
            (void)SSL_read(ssl, random_bytes, sizeof(random_bytes));
            SSL_free(ssl);
        } else {
            BIO_free(bio);
            SSL_free(ssl);
        }
        BIO_meth_free(method);
    }

    (void)RAND_bytes(random_bytes, sizeof(random_bytes));
    EVP_PKEY_CTX *kem = EVP_PKEY_CTX_new_from_name(NULL, "ML-KEM-768", NULL);
    if (kem != NULL) {
        (void)EVP_PKEY_encapsulate_init(kem, NULL);
        EVP_PKEY_CTX_free(kem);
    }
    EVP_PKEY_CTX *signature =
        EVP_PKEY_CTX_new_from_name(NULL, "ML-DSA-65", NULL);
    if (signature != NULL) {
        (void)EVP_PKEY_keygen_init(signature);
        EVP_PKEY_CTX_free(signature);
    }
    SSL_CTX_free(context);
    return 0;
}
