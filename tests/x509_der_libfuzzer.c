#include <openssl/err.h>
#include <openssl/x509.h>
#include <stdint.h>
#include <stddef.h>
#include <limits.h>

#define DER_INPUT_LIMIT 16384U

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (data == NULL || size == 0U || size > DER_INPUT_LIMIT ||
        size > (size_t)LONG_MAX)
        return 0;

    const unsigned char *cursor = data;
    X509 *certificate = d2i_X509(NULL, &cursor, (long)size);
    X509_free(certificate);
    ERR_clear_error();

    cursor = data;
    X509_CRL *crl = d2i_X509_CRL(NULL, &cursor, (long)size);
    X509_CRL_free(crl);
    ERR_clear_error();

    cursor = data;
    X509_REQ *request = d2i_X509_REQ(NULL, &cursor, (long)size);
    X509_REQ_free(request);
    ERR_clear_error();

    cursor = data;
    X509_NAME *name = d2i_X509_NAME(NULL, &cursor, (long)size);
    X509_NAME_free(name);
    ERR_clear_error();

    cursor = data;
    X509_EXTENSION *extension = d2i_X509_EXTENSION(NULL, &cursor, (long)size);
    X509_EXTENSION_free(extension);
    ERR_clear_error();

    return 0;
}
