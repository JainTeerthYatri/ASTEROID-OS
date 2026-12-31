#include <openssl/err.h>
#include <openssl/x509v3.h>
#include <openssl/ssl.h>
#include <openssl/x509_vfy.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>

#define DER_INPUT_LIMIT 16384U

static X509 *trusted_root;
static X509 *trusted_leaf;

static X509 *load_certificate(const char *path) {
    if (path == NULL || path[0] == '\0') return NULL;
    BIO *input = BIO_new_file(path, "rb");
    if (input == NULL) return NULL;
    X509 *certificate = d2i_X509_bio(input, NULL);
    BIO_free(input);
    return certificate;
}

int LLVMFuzzerInitialize(int *argc, char ***argv) {
    (void)argc;
    (void)argv;
    if (OPENSSL_init_crypto(OPENSSL_INIT_NO_LOAD_CONFIG, NULL) != 1)
        return -1;
    trusted_root = load_certificate(getenv("ASTEROID_X509_FUZZ_CA"));
    trusted_leaf = load_certificate(getenv("ASTEROID_X509_FUZZ_LEAF"));
    if (trusted_root == NULL || trusted_leaf == NULL) {
        X509_free(trusted_root);
        X509_free(trusted_leaf);
        trusted_root = NULL;
        trusted_leaf = NULL;
        return -1;
    }
    return 0;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (trusted_root == NULL || trusted_leaf == NULL || data == NULL ||
        size == 0U || size > DER_INPUT_LIMIT)
        return 0;

    const unsigned char *cursor = data;
    X509_CRL *candidate = d2i_X509_CRL(NULL, &cursor, (long)size);
    /* Only accept one complete DER object; reject trailing or concatenated data. */
    if (candidate != NULL && cursor != data + size) {
        X509_CRL_free(candidate);
        candidate = NULL;
    }
    if (candidate == NULL) {
        ERR_clear_error();
        return 0;
    }

    X509_STORE *store = X509_STORE_new();
    if (store != NULL &&
        X509_STORE_add_cert(store, trusted_root) == 1 &&
        X509_STORE_add_crl(store, candidate) == 1 &&
        X509_STORE_set_flags(store,
            X509_V_FLAG_X509_STRICT | X509_V_FLAG_CRL_CHECK |
            X509_V_FLAG_CRL_CHECK_ALL) == 1 &&
        X509_STORE_set_purpose(store, X509_PURPOSE_SSL_SERVER) == 1) {
        X509_STORE_CTX *context = X509_STORE_CTX_new();
        if (context != NULL) {
            if (X509_STORE_CTX_init(context, store, trusted_leaf, NULL) == 1) {
                X509_VERIFY_PARAM *param = X509_STORE_CTX_get0_param(context);
                if (param != NULL) {
                    X509_VERIFY_PARAM_set_auth_level(param, 1);
                    if (X509_VERIFY_PARAM_get_auth_level(param) == 1 &&
                        X509_VERIFY_PARAM_set1_host(
                            param, "asteroid.test", 0U) == 1) {
                        (void)X509_verify_cert(context);
                    }
                }
            }
            X509_STORE_CTX_free(context);
        }
    }
    X509_STORE_free(store);
    X509_CRL_free(candidate);
    ERR_clear_error();
    return 0;
}
