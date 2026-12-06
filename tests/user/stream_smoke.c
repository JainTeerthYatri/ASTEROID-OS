#include <asteroid/stream.h>
#include <stdint.h>

static __attribute__((noreturn)) void stream_test_exit(int32_t status) {
    register uint64_t number __asm__("rax") = 2U;
    register uint64_t code __asm__("rdi") = (uint64_t)(int64_t)status;
    __asm__ volatile ("int $0x80" : "+a"(number) : "D"(code) : "rcx", "r11", "memory", "cc");
    __builtin_unreachable();
}

__attribute__((noreturn)) void _start(void) {
    asteroid_stream_t accepted = {0U};
    asteroid_stream_t stale = {0x00000101U};
    if (asteroid_stream_status(&stale) != -9)
        stream_test_exit(8);
    if (asteroid_stream_wait(&stale, ASTEROID_STREAM_CONNECTED, 1U) != -9)
        stream_test_exit(9);
    if (asteroid_stream_wait(&stale, 0U, 1U) != ASTEROID_STREAM_EINVAL)
        stream_test_exit(10);
    if (asteroid_stream_listen(0U) != ASTEROID_STREAM_EINVAL)
        stream_test_exit(1);
    int32_t listen_result = asteroid_stream_listen(8089U);
    if (listen_result == 0) {
        if (asteroid_stream_accept(8089U, &accepted) != ASTEROID_STREAM_EAGAIN)
            stream_test_exit(3);
        if (accepted.id != 0U)
            stream_test_exit(4);
        if (asteroid_stream_unlisten(8089U) != 0)
            stream_test_exit(5);
    } else if (listen_result == -98) {
        /* The kernel intentionally refuses TCP when its RNG is unavailable.
           This still verifies the user-to-kernel syscall and errno ABI. */
        if (asteroid_stream_accept(8089U, &accepted) != -9)
            stream_test_exit(6);
        if (asteroid_stream_unlisten(8089U) != -9)
            stream_test_exit(7);
    } else {
        stream_test_exit(2);
    }
    /* Exercise the complete Ring 3 TCP client path against the QEMU host's
       deterministic echo peer. A missing RNG remains a fail-closed pass. */
    asteroid_stream_t client = {0U};
    int32_t connect_result = asteroid_stream_connect(
        40000U, 0x0A000202U, 18089U, &client);
    if (connect_result == -19) {
        /* QEMU without RDSEED must not create a TCP connection. */
    } else {
        if (connect_result != 0)
            stream_test_exit(100U + (uint32_t)(-connect_result));
        if (client.id == 0U) stream_test_exit(11);
        if (asteroid_stream_wait(&client, ASTEROID_STREAM_CONNECTED, 500U) !=
            ASTEROID_STREAM_CONNECTED)
            stream_test_exit(12);
        /* No peer data has been sent yet: this verifies a real timeout. */
        if (asteroid_stream_wait(&client, ASTEROID_STREAM_READABLE, 2U) != 0)
            stream_test_exit(13);
        static const uint8_t message[] = "ASTEROID_STREAM_ECHO_OK";
        if (asteroid_stream_send(&client, message, sizeof(message) - 1U) !=
            (int32_t)(sizeof(message) - 1U))
            stream_test_exit(14);
        if (asteroid_stream_wait(&client, ASTEROID_STREAM_READABLE, 500U) !=
            ASTEROID_STREAM_READABLE)
            stream_test_exit(15);
        uint8_t echoed[sizeof(message)] = {0};
        int32_t received = asteroid_stream_recv(
            &client, echoed, (uint32_t)sizeof(echoed));
        if (received != (int32_t)(sizeof(message) - 1U))
            stream_test_exit(16);
        for (uint32_t i = 0; i < sizeof(message) - 1U; ++i)
            if (echoed[i] != message[i]) stream_test_exit(17);
        if (asteroid_stream_wait(&client, ASTEROID_STREAM_CLOSING, 500U) !=
            ASTEROID_STREAM_CLOSING)
            stream_test_exit(18);
        asteroid_stream_t stale_client = client;
        if (asteroid_stream_close(&client) != 0 || client.id != 0U ||
            asteroid_stream_close(&client) != ASTEROID_STREAM_EINVAL)
            stream_test_exit(19);
        /* In LAST_ACK, WRITABLE is not ready. The wait returns -9 only
           after the peer ACK retires the kernel socket; timeout is a failure. */
        if (asteroid_stream_wait(&stale_client,
                ASTEROID_STREAM_WRITABLE, 500U) != -9)
            stream_test_exit(20);
    }
    stream_test_exit(0);
}
