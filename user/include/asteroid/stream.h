#ifndef ASTEROID_USER_STREAM_H
#define ASTEROID_USER_STREAM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Initial user ABI limits mirror the kernel's bounded TCP implementation. */
#define ASTEROID_STREAM_MAX_TRANSFER 512U

/* Kernel syscalls return negative errno values directly. */
#define ASTEROID_STREAM_EAGAIN (-11)
#define ASTEROID_STREAM_EFAULT (-14)
#define ASTEROID_STREAM_EINVAL (-22)
#define ASTEROID_STREAM_CONNECTED 0x01U
#define ASTEROID_STREAM_READABLE  0x02U
#define ASTEROID_STREAM_WRITABLE  0x04U
#define ASTEROID_STREAM_CLOSING   0x08U

typedef struct {
    uint32_t id;
} asteroid_stream_t;

/*
 * All operations are nonblocking.
 * connect(): returns 0 after creating the socket and starting the TCP handshake;
 * use status()/wait() for ASTEROID_STREAM_CONNECTED before sending. -11 means
 * ARP discovery is pending and the caller should retry after neighbor resolution.
 * accept()/recv(): return -11 when no completed connection/data is available.
 * send()/recv(): return a positive byte count on progress or a negative errno.
 * close(): invalidates the local handle only after the kernel accepts the close.
 */
int32_t asteroid_stream_listen(uint16_t local_port);
int32_t asteroid_stream_unlisten(uint16_t local_port);
int32_t asteroid_stream_accept(uint16_t local_port, asteroid_stream_t *out);
int32_t asteroid_stream_connect(uint16_t local_port, uint32_t remote_ipv4,
                                uint16_t remote_port, asteroid_stream_t *out);
/* Nonblocking readiness snapshot. */
int32_t asteroid_stream_status(asteroid_stream_t *stream);
/* Blocks the calling task until one requested readiness bit is set.
   timeout_ticks==0 waits indefinitely; a positive timeout returns 0 on expiry.
   The kernel sleeps with interrupts enabled and is resumed by scheduler ticks. */
int32_t asteroid_stream_wait(asteroid_stream_t *stream, uint32_t events,
                             uint64_t timeout_ticks);
int32_t asteroid_stream_send(asteroid_stream_t *stream, const void *data,
                             uint32_t length);
int32_t asteroid_stream_recv(asteroid_stream_t *stream, void *buffer,
                             uint32_t capacity);
int32_t asteroid_stream_close(asteroid_stream_t *stream);

#ifdef __cplusplus
}
#endif

#endif
