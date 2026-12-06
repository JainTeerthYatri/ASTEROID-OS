#ifndef ASTEROID_OPENSSL_RAND_H
#define ASTEROID_OPENSSL_RAND_H

/* Install the OpenSSL RAND adapter backed exclusively by ASTEROID_CAP_RANDOM. */
int asteroid_openssl_install_rand_method(void);

#endif
