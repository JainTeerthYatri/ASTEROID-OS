#include <openssl/err.h>
#include <openssl/x509.h>
#include <stdint.h>
#include <stddef.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (data == NULL || size == 0U || size > 16384U || size > (size_t)LONG_MAX)
        return 0;

    const unsigned char *cursor = data;
    X509 *certificate = d2i_X509(NULL, &cursor, (long)size);
    X509_free(certificate);
    ERR_clear_error();

    cursor = data;
    X509_CRL *crl = d2i_X509_CRL(NULL, &cursor, (long)size);
    X509_CRL_free(crl);
    ERR_clear_error();
    return 0;
}
