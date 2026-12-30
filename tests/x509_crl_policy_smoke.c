#include <openssl/x509v3.h>
#include <openssl/err.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static X509 *load_certificate(const char *path) {
    BIO *bio = BIO_new_file(path, "rb");
    if (bio == NULL) return NULL;
    X509 *value = d2i_X509_bio(bio, NULL);
    BIO_free(bio);
    return value;
}

static X509_CRL *load_crl(const char *path) {
    BIO *bio = BIO_new_file(path, "rb");
    if (bio == NULL) return NULL;
    X509_CRL *value = d2i_X509_CRL_bio(bio, NULL);
    BIO_free(bio);
    return value;
}

static int verify_with_crl(X509 *root, X509 *leaf, X509_CRL *crl,
                           int expected_error) {
    X509_STORE *store = X509_STORE_new();
    X509_STORE_CTX *context = X509_STORE_CTX_new();
    if (store == NULL || context == NULL) {
        X509_STORE_free(store);
        X509_STORE_CTX_free(context);
        return 0;
    }
    int ok = X509_STORE_add_cert(store, root) == 1 &&
        X509_STORE_add_crl(store, crl) == 1 &&
        X509_STORE_set_flags(store,
            X509_V_FLAG_X509_STRICT | X509_V_FLAG_CRL_CHECK |
            X509_V_FLAG_CRL_CHECK_ALL) == 1 &&
        X509_STORE_CTX_init(context, store, leaf, NULL) == 1;
    if (ok) {
        X509_VERIFY_PARAM *param = X509_STORE_CTX_get0_param(context);
        ok = param != NULL &&
            X509_VERIFY_PARAM_set_purpose(param, X509_PURPOSE_SSL_SERVER) == 1 &&
            X509_VERIFY_PARAM_set1_host(param, "asteroid.test", 0U) == 1;
        X509_VERIFY_PARAM_set_auth_level(param, 1);
        if (ok) {
            int verified = X509_verify_cert(context);
            int actual_error = X509_STORE_CTX_get_error(context);
            ok = expected_error == X509_V_OK
                ? verified == 1
                : verified == 0 && actual_error == expected_error;
        }
    }
    X509_STORE_CTX_free(context);
    X509_STORE_free(store);
    ERR_clear_error();
    return ok;
}

int main(int argc, char **argv) {
    if (argc != 5) return 2;
    if (OPENSSL_init_crypto(OPENSSL_INIT_NO_LOAD_CONFIG, NULL) != 1)
        return 3;
    X509 *root = load_certificate(argv[1]);
    X509 *leaf = load_certificate(argv[2]);
    X509_CRL *clean = load_crl(argv[3]);
    X509_CRL *revoked = load_crl(argv[4]);
    int ok = root != NULL && leaf != NULL && clean != NULL && revoked != NULL &&
        verify_with_crl(root, leaf, clean, X509_V_OK) &&
        verify_with_crl(root, leaf, revoked, X509_V_ERR_CERT_REVOKED);
    X509_CRL_free(revoked);
    X509_CRL_free(clean);
    X509_free(leaf);
    X509_free(root);
    if (!ok) {
        fprintf(stderr, "X509_CRL_POLICY_SMOKE_FAILED\n");
        return 1;
    }
    puts("X509_CRL_POLICY_SMOKE_OK");
    return 0;
}
