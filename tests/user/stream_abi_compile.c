#include <asteroid/stream.h>
#include <stdint.h>

int32_t asteroid_stream_abi_smoke(uint32_t address, void *buffer) {
    asteroid_stream_t stream = {0U};
    int32_t result = asteroid_stream_connect(40000U, address, 443U, &stream);
    if (result == ASTEROID_STREAM_EAGAIN) return result;
    if (result != 0) return result;
    result = asteroid_stream_wait(&stream, ASTEROID_STREAM_CONNECTED, 1U);\n    if (result < 0) return result;\n    result = asteroid_stream_status(&stream);\n    if (result < 0) return result;\n    result = asteroid_stream_send(&stream, buffer, 1U);
    if (result < 0) return result;
    result = asteroid_stream_recv(&stream, buffer, 1U);
    if (result < 0 && result != ASTEROID_STREAM_EAGAIN) return result;
    return asteroid_stream_close(&stream);
}
