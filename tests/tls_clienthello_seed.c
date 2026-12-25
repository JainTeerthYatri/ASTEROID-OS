#include <openssl/ssl.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    SSL_CTX *context = SSL_CTX_new(TLS_client_method());
    SSL *client = NULL;
    BIO *read_bio = NULL;
    BIO *write_bio = NULL;
    unsigned char *hello = NULL;
    size_t pending = 0U;
    int result = 1;

    if (context == NULL ||
        SSL_CTX_set_min_proto_version(context, TLS1_3_VERSION) != 1 ||
        SSL_CTX_set_max_proto_version(context, TLS1_3_VERSION) != 1)
        goto cleanup;
    client = SSL_new(context);
    read_bio = BIO_new(BIO_s_mem());
    write_bio = BIO_new(BIO_s_mem());
    if (client == NULL || read_bio == NULL || write_bio == NULL)
        goto cleanup;

    SSL_set_bio(client, read_bio, write_bio);
    read_bio = NULL;
    write_bio = NULL;
    SSL_set_connect_state(client);
    (void)SSL_do_handshake(client);

    pending = BIO_ctrl_pending(SSL_get_wbio(client));
    if (pending == 0U || pending > 8192U) goto cleanup;
    hello = OPENSSL_malloc(pending);
    if (hello == NULL ||
        BIO_read(SSL_get_wbio(client), hello, (int)pending) != (int)pending)
        goto cleanup;

    FILE *output = fopen(argv[1], "wb");
    if (output == NULL) goto cleanup;
    if (fwrite(hello, 1U, pending, output) != pending) {
        fclose(output);
        goto cleanup;
    }
    if (fclose(output) != 0) goto cleanup;
    result = 0;

cleanup:
    OPENSSL_clear_free(hello, pending);
    SSL_free(client);
    BIO_free(read_bio);
    BIO_free(write_bio);
    SSL_CTX_free(context);
    OPENSSL_cleanup();
    return result;
}
