#include <asteroid/roughtime.h>
#include <stdint.h>
#include <stddef.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static const uint8_t nonce[ASTEROID_ROUGHTIME_NONCE_BYTES] = {
        0x41,0x53,0x54,0x45,0x52,0x4f,0x49,0x44,
        0x2d,0x52,0x54,0x2d,0x46,0x55,0x5a,0x5a,
        0x2d,0x4e,0x4f,0x4e,0x43,0x45,0x2d,0x30,
        0x30,0x30,0x30,0x30,0x30,0x30,0x31
    };
    static const uint8_t pinned_key[ASTEROID_ROUGHTIME_PUBLIC_KEY_BYTES] = {
        0x7d,0x91,0x3a,0x55,0x10,0x2c,0x88,0x61,
        0x42,0x0e,0x9b,0x73,0xa4,0x19,0x5f,0xc2,
        0x33,0x6d,0xe8,0x04,0x71,0xb5,0x2a,0x9c,
        0x0f,0x64,0xd3,0x87,0x21,0xaa,0x5e,0xf0
    };
    uint8_t request[ASTEROID_ROUGHTIME_PACKET_BYTES];
    size_t request_length = 0U;
    asteroid_roughtime_sample_t sample;
    if (data == NULL || size > ASTEROID_ROUGHTIME_PACKET_BYTES) return 0;
    if (asteroid_roughtime_build_request(nonce, pinned_key, request,
            sizeof(request), &request_length) != 0) return 0;
    /* Fuzz both trust boundaries: arbitrary response bytes against a valid
       locally built request, and arbitrary request bytes against a bounded
       response candidate. This reaches request-map parsing as well as the
       response/delegation/SREP parsers without trusting fuzzer input. */
    (void)asteroid_roughtime_verify_response(request, request_length,
        data, size, nonce, pinned_key,
        ASTEROID_ROUGHTIME_MAX_RADIUS_SECONDS, &sample);
    (void)asteroid_roughtime_verify_response(data, size,
        request, request_length, nonce, pinned_key,
        ASTEROID_ROUGHTIME_MAX_RADIUS_SECONDS, &sample);
    return 0;
}
