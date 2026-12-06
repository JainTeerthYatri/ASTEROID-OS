#ifndef ASTEROID_USER_RANDOM_H
#define ASTEROID_USER_RANDOM_H

#include <stdint.h>

/* Fill a Ring 3 buffer with kernel CSPRNG output. Returns 0 or -errno.
   Requires ASTEROID_CAP_RANDOM; requests are limited to 4096 bytes. */
int32_t asteroid_random_bytes(void *buffer, uint32_t length);

#endif
