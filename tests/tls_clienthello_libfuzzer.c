#include <openssl/err.h>
#include <openssl/ssl.h>
#include <stdint.h>
#include <stdlib.h>

static SSL_CTX *server_context;

static void fuzz_cleanup(void) {
    SSL_CTX_free(server_context);
    server_context = NULL;
    OPENSSL_cleanup();
}

int LLVMFuzzerInitialize(int *argc, char ***argv) {
    (void)argc;
    (void)argv;
    if (OPENSSL_init_ssl(OPENSSL_INIT_NO_LOAD_CONFIG, NULL) != 1)
        return -1;
    server_context = SSL_CTX_new(TLS_server_method());
    if (server_context == NULL ||
        SSL_CTX_set_min_proto_version(server_context, TLS1_2_VERSION) != 1 ||
        SSL_CTX_set_max_proto_version(server_context, TLS1_3_VERSION) != 1)
        return -1;
    if (atexit(fuzz_cleanup) != 0) return -1;
    return 0;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (server_context == NULL || size > 8192U) return 0;

    SSL *server = SSL_new(server_context);
    BIO *read_bio = NULL;
    BIO *write_bio = BIO_new(BIO_s_mem());
    if (size == 0U) {
        read_bio = BIO_new(BIO_s_mem());
        if (read_bio != NULL) BIO_set_mem_eof_return(read_bio, 0);
    } else {
        read_bio = BIO_new_mem_buf(data, (int)size);
    }

    if (server == NULL || read_bio == NULL || write_bio == NULL) {
        SSL_free(server);
        BIO_free(read_bio);
        BIO_free(write_bio);
        return 0;
    }

    SSL_set_bio(server, read_bio, write_bio);
    SSL_set_accept_state(server);
    (void)SSL_do_handshake(server);
    SSL_free(server);
    ERR_clear_error();
    return 0;
}
