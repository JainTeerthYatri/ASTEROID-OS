#include <openssl/err.h>
#include <openssl/ssl.h>
#include <stdint.h>
#include <stddef.h>

#define INPUT_LIMIT 8192U

static SSL_CTX *server_context;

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
    return 0;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (server_context == NULL || data == NULL || size > INPUT_LIMIT)
        return 0;

    SSL *server = SSL_new(server_context);
    BIO *input = BIO_new(BIO_s_mem());
    BIO *output = BIO_new(BIO_s_mem());
    if (server == NULL || input == NULL || output == NULL) {
        SSL_free(server);
        BIO_free(input);
        BIO_free(output);
        return 0;
    }

    BIO_set_mem_eof_return(input, -1);
    SSL_set_bio(server, input, output);
    SSL_set_accept_state(server);

    size_t offset = 0U;
    while (offset < size) {
        size_t chunk = 1U + (size_t)(data[offset] & 0x1fU);
        if (chunk > size - offset)
            chunk = size - offset;
        int written = BIO_write(input, data + offset, (int)chunk);
        if (written <= 0)
            break;
        offset += (size_t)written;

        int result = SSL_do_handshake(server);
        if (result == 1)
            break;
        int error = SSL_get_error(server, result);
        if (error != SSL_ERROR_WANT_READ && error != SSL_ERROR_WANT_WRITE)
            break;
        (void)BIO_reset(output);
    }

    if (offset == size) {
        BIO_set_mem_eof_return(input, 0);
        int result = SSL_do_handshake(server);
        (void)SSL_get_error(server, result);
    }

    SSL_free(server);
    ERR_clear_error();
    return 0;
}
