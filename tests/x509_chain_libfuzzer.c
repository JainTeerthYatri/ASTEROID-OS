#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509_vfy.h>
#include <openssl/x509v3.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>

#define DER_INPUT_LIMIT 16384U

static X509_STORE *trust_store;

int LLVMFuzzerInitialize(int *argc, char ***argv) {
    (void)argc;
    (void)argv;
    if (OPENSSL_init_crypto(OPENSSL_INIT_NO_LOAD_CONFIG, NULL) != 1)
        return -1;

    const char *ca_path = getenv("ASTEROID_X509_FUZZ_CA");
    if (ca_path == NULL || ca_path[0] == '\0')
        return -1;

    BIO *input = BIO_new_file(ca_path, "rb");
    if (input == NULL)
        return -1;
    X509 *root = d2i_X509_bio(input, NULL);
    BIO_free(input);
    if (root == NULL)
        return -1;

    trust_store = X509_STORE_new();
    if (trust_store == NULL || X509_STORE_add_cert(trust_store, root) != 1) {
        X509_free(root);
        X509_STORE_free(trust_store);
        trust_store = NULL;
        return -1;
    }
    X509_free(root);
    if (X509_STORE_set_purpose(trust_store, X509_PURPOSE_SSL_SERVER) != 1) {
        X509_STORE_free(trust_store);
        trust_store = NULL;
        return -1;
    }
    X509_VERIFY_PARAM_set_auth_level(X509_STORE_get0_param(trust_store), 1);
    return 0;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (trust_store == NULL || data == NULL || size == 0U ||
        size > DER_INPUT_LIMIT)
        return 0;

    const unsigned char *cursor = data;
    X509 *candidate = d2i_X509(NULL, &cursor, (long)size);
    /* A fuzz input must be exactly one DER certificate, never a valid prefix. */
    if (candidate != NULL && cursor != data + size) {
        X509_free(candidate);
        candidate = NULL;
    }
    if (candidate == NULL) {
        ERR_clear_error();
        return 0;
    }

    X509_STORE_CTX *context = X509_STORE_CTX_new();
    if (context != NULL) {
        if (X509_STORE_CTX_init(context, trust_store, candidate, NULL) == 1) {
            X509_VERIFY_PARAM *param = X509_STORE_CTX_get0_param(context);
            if (param != NULL) {
                X509_VERIFY_PARAM_set_hostflags(param,
                    X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS);
                if (X509_VERIFY_PARAM_set1_host(
                        param, "asteroid.test", 0U) == 1)
                    (void)X509_verify_cert(context);
            }
        }
        X509_STORE_CTX_free(context);
    }

    X509_free(candidate);
    ERR_clear_error();
    return 0;
}
