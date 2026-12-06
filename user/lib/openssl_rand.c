#include <asteroid/openssl_rand.h>
#include <asteroid/random.h>
#include <openssl/crypto.h>
#include <openssl/rand.h>
#include <stdint.h>

/* OpenSSL must never fall back to host/POSIX entropy in ASTEROID. Route every
   RAND request directly to the capability-gated kernel CSPRNG. */
static int asteroid_openssl_rand_bytes(unsigned char *output, int length) {
    if (length < 0 || (uint32_t)length > 4096U ||
        (length != 0 && output == NULL))
        return 0;
    if (asteroid_random_bytes(output, (uint32_t)length) == 0)
        return 1;
    /* Never leave partially filled entropy in a failed OpenSSL request. */
    if (length != 0)
        OPENSSL_cleanse(output, (size_t)length);
    return 0;
}

static int asteroid_openssl_rand_status(void) {
    unsigned char probe = 0U;
    int ready = asteroid_random_bytes(&probe, 1U) == 0;
    OPENSSL_cleanse(&probe, sizeof(probe));
    return ready;
}

static int asteroid_openssl_rand_seed(const void *buffer, int length) {
    /* Caller-supplied bytes are not credited as entropy. */
    (void)buffer;
    (void)length;
    return 0;
}

static int asteroid_openssl_rand_add(const void *buffer, int length,
                                      double entropy) {
    (void)buffer;
    (void)length;
    (void)entropy;
    return 0;
}

static void asteroid_openssl_rand_cleanup(void) { }

static RAND_METHOD asteroid_openssl_rand_method = {
    .seed = asteroid_openssl_rand_seed,
    .bytes = asteroid_openssl_rand_bytes,
    .cleanup = asteroid_openssl_rand_cleanup,
    .add = asteroid_openssl_rand_add,
    .pseudorand = asteroid_openssl_rand_bytes,
    .status = asteroid_openssl_rand_status
};

int asteroid_openssl_install_rand_method(void) {
    return RAND_set_rand_method(&asteroid_openssl_rand_method) == 1;
}
