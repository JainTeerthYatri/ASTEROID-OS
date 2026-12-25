#include <openssl/err.h>
#include <openssl/ssl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FUZZ_INPUT_CAPACITY 4096U
#define FUZZ_ITERATIONS 8192U

static uint32_t fuzz_next(uint32_t *state) {
    uint32_t value = *state;
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    *state = value;
    return value;
}

static int build_client_hello(SSL_CTX *context,
                              unsigned char *output,
                              size_t output_capacity,
                              size_t *output_length) {
    SSL *client = SSL_new(context);
    BIO *read_bio = BIO_new(BIO_s_mem());
    BIO *write_bio = BIO_new(BIO_s_mem());
    if (client == NULL || read_bio == NULL || write_bio == NULL) {
        SSL_free(client);
        BIO_free(read_bio);
        BIO_free(write_bio);
        return 0;
    }

    SSL_set_bio(client, read_bio, write_bio);
    SSL_set_connect_state(client);
    (void)SSL_do_handshake(client);

    size_t pending = BIO_ctrl_pending(write_bio);
    int copied = 0;
    if (pending != 0U && pending <= output_capacity)
        copied = BIO_read(write_bio, output, (int)pending);
    SSL_free(client);
    if (copied <= 0) return 0;
    *output_length = (size_t)copied;
    return 1;
}

static int parse_mutated_client_hello(SSL_CTX *server_context,
                                      const unsigned char *input,
                                      size_t input_length) {
    SSL *server = SSL_new(server_context);
    BIO *read_bio = NULL;
    BIO *write_bio = BIO_new(BIO_s_mem());
    if (input_length == 0U) {
        read_bio = BIO_new(BIO_s_mem());
        if (read_bio != NULL) BIO_set_mem_eof_return(read_bio, 0);
    } else if (input_length <= (size_t)INT32_MAX) {
        read_bio = BIO_new_mem_buf(input, (int)input_length);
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
    return 1;
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;

    SSL_CTX *client_context = SSL_CTX_new(TLS_client_method());
    SSL_CTX *server_context = SSL_CTX_new(TLS_server_method());
    if (client_context == NULL || server_context == NULL ||
        SSL_CTX_set_min_proto_version(client_context, TLS1_3_VERSION) != 1 ||
        SSL_CTX_set_max_proto_version(client_context, TLS1_3_VERSION) != 1 ||
        SSL_CTX_set_min_proto_version(server_context, TLS1_3_VERSION) != 1 ||
        SSL_CTX_set_max_proto_version(server_context, TLS1_3_VERSION) != 1 ||
        SSL_CTX_use_certificate_file(server_context, argv[1],
                                    SSL_FILETYPE_PEM) != 1 ||
        SSL_CTX_use_PrivateKey_file(server_context, argv[2],
                                    SSL_FILETYPE_PEM) != 1 ||
        SSL_CTX_check_private_key(server_context) != 1) {
        SSL_CTX_free(server_context);
        SSL_CTX_free(client_context);
        return 3;
    }

    unsigned char client_hello[FUZZ_INPUT_CAPACITY];
    unsigned char mutated[FUZZ_INPUT_CAPACITY];
    size_t client_hello_length = 0U;
    if (!build_client_hello(client_context, client_hello,
                            sizeof(client_hello), &client_hello_length)) {
        SSL_CTX_free(server_context);
        SSL_CTX_free(client_context);
        return 4;
    }

    uint32_t state = 0xA57E2019U;
    for (uint32_t iteration = 0U; iteration < FUZZ_ITERATIONS; ++iteration) {
        size_t length = client_hello_length;
        memcpy(mutated, client_hello, client_hello_length);

        switch (iteration % 5U) {
        case 0U:
            length = (size_t)(fuzz_next(&state) %
                              (uint32_t)(client_hello_length + 1U));
            break;
        case 1U:
            for (uint32_t n = 0U; n < 1U + (fuzz_next(&state) % 4U); ++n) {
                size_t offset = (size_t)(fuzz_next(&state) %
                                         (uint32_t)client_hello_length);
                mutated[offset] ^= (unsigned char)fuzz_next(&state);
            }
            break;
        case 2U:
            if (length >= 5U) {
                mutated[1] = (unsigned char)fuzz_next(&state);
                mutated[2] = (unsigned char)fuzz_next(&state);
                mutated[3] = (unsigned char)fuzz_next(&state);
                mutated[4] = (unsigned char)fuzz_next(&state);
            }
            break;
        case 3U:
            if (length >= 9U) {
                mutated[6] = (unsigned char)fuzz_next(&state);
                mutated[7] = (unsigned char)fuzz_next(&state);
                mutated[8] = (unsigned char)fuzz_next(&state);
            }
            break;
        default:
            length = (size_t)(fuzz_next(&state) % FUZZ_INPUT_CAPACITY);
            for (size_t n = 0U; n < length; ++n)
                mutated[n] = (unsigned char)fuzz_next(&state);
            if (length >= 5U) {
                mutated[0] = 0x16U;
                mutated[1] = 0x03U;
                mutated[2] = 0x01U;
                mutated[3] = (unsigned char)((length - 5U) >> 8);
                mutated[4] = (unsigned char)(length - 5U);
            }
            break;
        }

        if (!parse_mutated_client_hello(server_context, mutated, length)) {
            OPENSSL_cleanse(mutated, sizeof(mutated));
            OPENSSL_cleanse(client_hello, sizeof(client_hello));
            SSL_CTX_free(server_context);
            SSL_CTX_free(client_context);
            return 5;
        }
    }

    OPENSSL_cleanse(mutated, sizeof(mutated));
    OPENSSL_cleanse(client_hello, sizeof(client_hello));
    SSL_CTX_free(server_context);
    SSL_CTX_free(client_context);
    OPENSSL_cleanup();
    puts("TLS_CLIENTHELLO_ASAN_UBSAN_MUTATION_SMOKE_OK");
    return 0;
}
