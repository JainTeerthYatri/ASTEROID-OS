#include <asteroid/tls_stream.h>
#include <asteroid/syscall.h>
#include <openssl/bio.h>
#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/x509_vfy.h>
#include <stdint.h>
#include <stddef.h>

#define ASTEROID_TLS_BIO_CHUNK 512U

typedef struct {
    asteroid_stream_t stream;
    uint64_t start_ticks;
    uint64_t timeout_ticks;
    int close_stream;
} asteroid_tls_bio_data_t;

static BIO_METHOD *asteroid_tls_bio_method;
static int asteroid_tls_policy_ex_index = -1;

static int asteroid_tls_policy_index(void) {
    if (asteroid_tls_policy_ex_index >= 0)
        return asteroid_tls_policy_ex_index;
    int index = SSL_get_ex_new_index(0, NULL, NULL, NULL, NULL);
    if (index < 0) return -1;
    asteroid_tls_policy_ex_index = index;
    return index;
}

static int asteroid_tls_verify_peer(X509_STORE_CTX *context, void *argument) {
    (void)argument;
    SSL *ssl = context != NULL ? (SSL *)X509_STORE_CTX_get_ex_data(
        context, SSL_get_ex_data_X509_STORE_CTX_idx()) : NULL;
    int index = asteroid_tls_policy_index();
    const asteroid_tls_peer_policy_t *policy =
        ssl != NULL && index >= 0
            ? (const asteroid_tls_peer_policy_t *)SSL_get_ex_data(ssl, index)
            : NULL;
    if (context == NULL || policy == NULL ||
        policy->trust_store == NULL || policy->trusted_time == NULL ||
        policy->hostname == NULL ||
        policy->maximum_uncertainty_milliseconds == 0U) {
        if (context != NULL)
            X509_STORE_CTX_set_error(context, X509_V_ERR_INVALID_CALL);
        return 0;
    }

    X509 *leaf = X509_STORE_CTX_get0_cert(context);
    STACK_OF(X509) *untrusted = X509_STORE_CTX_get0_untrusted(context);
    if (leaf == NULL) {
        X509_STORE_CTX_set_error(context, X509_V_ERR_UNABLE_TO_DECODE_ISSUER_PUBLIC_KEY);
        return 0;
    }

    int32_t result = asteroid_x509_verify_server(
        policy->trust_store, leaf, untrusted, policy->hostname,
        policy->trusted_time, policy->maximum_uncertainty_milliseconds);
    if (result != 0) {
        X509_STORE_CTX_set_error(context,
            result == -11 ? X509_V_ERR_CERT_HAS_EXPIRED :
            result == -13 ? X509_V_ERR_CERT_REJECTED :
            X509_V_ERR_UNSPECIFIED);
        return 0;
    }
    X509_STORE_CTX_set_error(context, X509_V_OK);
    return 1;
}

int32_t asteroid_tls_stream_set_peer_policy(
    SSL *ssl, const asteroid_tls_peer_policy_t *policy) {
    if (ssl == NULL || policy == NULL || policy->trust_store == NULL ||
        policy->trusted_time == NULL || policy->hostname == NULL ||
        policy->maximum_uncertainty_milliseconds == 0U)
        return -22;

    size_t hostname_length = 0U;
    while (hostname_length <= 253U && policy->hostname[hostname_length] != '\0')
        ++hostname_length;
    if (hostname_length == 0U || hostname_length > 253U)
        return -22;

    SSL_CTX *context = SSL_get_SSL_CTX(ssl);
    if (context == NULL) return -22;

    /* Complete the fallible SNI setup before publishing the peer policy or
       changing the shared context's fail-closed verification callback. */
    if (SSL_set_tlsext_host_name(ssl, policy->hostname) != 1)
        return -5;
    int index = asteroid_tls_policy_index();
    if (index < 0 || SSL_set_ex_data(ssl, index, (void *)policy) != 1)
        return -12;

    SSL_CTX_set_cert_verify_callback(context, asteroid_tls_verify_peer, NULL);
    SSL_set_verify(ssl, SSL_VERIFY_PEER, NULL);
    return 0;
}

static uint64_t asteroid_tls_ticks(void) {
    register uint64_t number __asm__("rax") = ASTEROID_SYS_TICKS;
    __asm__ volatile ("int $0x80" : "+a"(number) : :
                      "memory", "rcx", "r11");
    return number;
}

static int asteroid_tls_wait(asteroid_tls_bio_data_t *data,
                             uint32_t events) {
    uint64_t now = asteroid_tls_ticks();
    if (now < data->start_ticks) return -1;
    uint64_t elapsed = now - data->start_ticks;
    if (elapsed >= data->timeout_ticks) return 0;
    uint64_t remaining = data->timeout_ticks - elapsed;
    int32_t waited = asteroid_stream_wait(&data->stream, events, remaining);
    if (waited > 0) return 1;
    return waited;
}

static int asteroid_tls_bio_create(BIO *bio) {
    BIO_set_data(bio, NULL);
    BIO_set_init(bio, 1);
    BIO_set_shutdown(bio, 1);
    return 1;
}

static int asteroid_tls_bio_destroy(BIO *bio) {
    if (bio == NULL) return 0;
    asteroid_tls_bio_data_t *data =
        (asteroid_tls_bio_data_t *)BIO_get_data(bio);
    if (data != NULL) {
        if (data->close_stream && data->stream.id != 0U)
            (void)asteroid_stream_close(&data->stream);
        OPENSSL_cleanse(data, sizeof(*data));
        OPENSSL_free(data);
        BIO_set_data(bio, NULL);
    }
    BIO_set_init(bio, 0);
    return 1;
}

static int asteroid_tls_bio_read(BIO *bio, char *out, int out_length) {
    if (bio == NULL || out == NULL || out_length <= 0) return 0;
    BIO_clear_retry_flags(bio);
    asteroid_tls_bio_data_t *data =
        (asteroid_tls_bio_data_t *)BIO_get_data(bio);
    if (data == NULL || data->stream.id == 0U) return -1;
    uint32_t chunk = (uint32_t)out_length;
    if (chunk > ASTEROID_TLS_BIO_CHUNK) chunk = ASTEROID_TLS_BIO_CHUNK;

    for (;;) {
        int32_t received = asteroid_stream_recv(&data->stream, out, chunk);
        if (received > 0) return received;
        if (received == 0) return 0;
        if (received != -11 && received != -107) return -1;

        uint32_t events = ASTEROID_STREAM_READABLE |
                          ASTEROID_STREAM_CLOSING;
        if (received == -107)
            events |= ASTEROID_STREAM_CONNECTED;
        int waited = asteroid_tls_wait(data, events);
        if (waited <= 0) return -1;
        int32_t status = asteroid_stream_status(&data->stream);
        if (status < 0 ||
            ((uint32_t)status & ASTEROID_STREAM_CLOSING) != 0U)
            return 0;
    }
}

static int asteroid_tls_bio_write(BIO *bio, const char *input,
                                  int input_length) {
    if (bio == NULL || input == NULL || input_length <= 0) return 0;
    BIO_clear_retry_flags(bio);
    asteroid_tls_bio_data_t *data =
        (asteroid_tls_bio_data_t *)BIO_get_data(bio);
    if (data == NULL || data->stream.id == 0U) return -1;
    uint32_t chunk = (uint32_t)input_length;
    if (chunk > ASTEROID_TLS_BIO_CHUNK) chunk = ASTEROID_TLS_BIO_CHUNK;

    for (;;) {
        int32_t sent = asteroid_stream_send(&data->stream, input, chunk);
        if (sent > 0) return sent;
        if (sent != -11 && sent != -107) return -1;

        uint32_t events = ASTEROID_STREAM_WRITABLE |
                          ASTEROID_STREAM_CLOSING;
        if (sent == -107)
            events |= ASTEROID_STREAM_CONNECTED;
        int waited = asteroid_tls_wait(data, events);
        if (waited <= 0) return -1;
        int32_t status = asteroid_stream_status(&data->stream);
        if (status < 0 ||
            ((uint32_t)status & ASTEROID_STREAM_CLOSING) != 0U)
            return -1;
    }
}

static long asteroid_tls_bio_ctrl(BIO *bio, int command, long number,
                                  void *pointer) {
    (void)pointer;
    asteroid_tls_bio_data_t *data =
        (asteroid_tls_bio_data_t *)BIO_get_data(bio);
    switch (command) {
    case BIO_CTRL_FLUSH:
    case BIO_CTRL_DUP:
    case BIO_CTRL_PUSH:
    case BIO_CTRL_POP:
        return 1;
    case BIO_CTRL_GET_CLOSE:
        return data != NULL ? data->close_stream : 0;
    case BIO_CTRL_SET_CLOSE:
        if (data != NULL) data->close_stream = (int)number;
        return 1;
    case BIO_CTRL_PENDING:
        if (data != NULL && data->stream.id != 0U) {
            int32_t status = asteroid_stream_status(&data->stream);
            return status > 0 &&
                (((uint32_t)status & ASTEROID_STREAM_READABLE) != 0U)
                ? 1L : 0L;
        }
        return 0;
    case BIO_CTRL_WPENDING:
        return 0;
    case BIO_CTRL_EOF:
        if (data != NULL && data->stream.id != 0U) {
            int32_t status = asteroid_stream_status(&data->stream);
            return status > 0 &&
                (((uint32_t)status & ASTEROID_STREAM_CLOSING) != 0U)
                ? 1L : 0L;
        }
        return 1;
    case BIO_CTRL_RESET:
        return 0;
    default:
        return 0;
    }
}

static int asteroid_tls_bio_method_init(void) {
    if (asteroid_tls_bio_method != NULL) return 1;
    BIO_METHOD *method = BIO_meth_new(
        BIO_TYPE_SOURCE_SINK | BIO_get_new_index(), "asteroid-ring3-tcp");
    if (method == NULL) return 0;
    if (BIO_meth_set_create(method, asteroid_tls_bio_create) != 1 ||
        BIO_meth_set_destroy(method, asteroid_tls_bio_destroy) != 1 ||
        BIO_meth_set_read(method, asteroid_tls_bio_read) != 1 ||
        BIO_meth_set_write(method, asteroid_tls_bio_write) != 1 ||
        BIO_meth_set_ctrl(method, asteroid_tls_bio_ctrl) != 1) {
        BIO_meth_free(method);
        return 0;
    }
    asteroid_tls_bio_method = method;
    return 1;
}

int32_t asteroid_tls_stream_attach(SSL *ssl, uint32_t remote_ipv4,
                                   uint16_t remote_port, uint16_t local_port,
                                   uint64_t timeout_ticks) {
    int policy_index = asteroid_tls_policy_index();
    if (ssl == NULL || remote_ipv4 == 0U || remote_port == 0U ||
        local_port == 0U || timeout_ticks == 0U || policy_index < 0 ||
        SSL_get_ex_data(ssl, policy_index) == NULL)
        return -22;
    if (!asteroid_tls_bio_method_init()) return -12;

    BIO *bio = BIO_new(asteroid_tls_bio_method);
    if (bio == NULL) return -12;
    asteroid_tls_bio_data_t *data =
        (asteroid_tls_bio_data_t *)OPENSSL_zalloc(sizeof(*data));
    if (data == NULL) {
        BIO_free(bio);
        return -12;
    }

    int32_t result = asteroid_stream_connect(local_port, remote_ipv4,
                                              remote_port, &data->stream);
    if (result != 0 || data->stream.id == 0U) {
        OPENSSL_cleanse(data, sizeof(*data));
        OPENSSL_free(data);
        BIO_free(bio);
        return result != 0 ? result : -5;
    }

    data->start_ticks = asteroid_tls_ticks();
    data->timeout_ticks = timeout_ticks;
    data->close_stream = 1;
    BIO_set_data(bio, data);
    BIO_set_init(bio, 1);
    BIO_set_shutdown(bio, 1);
    SSL_set_bio(ssl, bio, bio);
    SSL_set_connect_state(ssl);
    return 0;
}
