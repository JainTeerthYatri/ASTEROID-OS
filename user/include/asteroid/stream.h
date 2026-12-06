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

typedef struct {
    uint32_t id;
} asteroid_stream_t;

/*
 * All operations are nonblocking.
 * connect(): returns 0 when connected; -11 means ARP discovery is pending and
 * the caller should retry after the network stack processes the neighbor reply.
 * accept()/recv(): return -11 when no completed connection/data is available.
 * send()/recv(): return a positive byte count on progress or a negative errno.
 * close(): invalidates the local handle only after the kernel accepts the close.
 */
int32_t asteroid_stream_listen(uint16_t local_port);
int32_t asteroid_stream_unlisten(uint16_t local_port);
int32_t asteroid_stream_accept(uint16_t local_port, asteroid_stream_t *out);
int32_t asteroid_stream_connect(uint16_t local_port, uint32_t remote_ipv4,
                                uint16_t remote_port, asteroid_stream_t *out);
int32_t asteroid_stream_send(asteroid_stream_t *stream, const void *data,
                             uint32_t length);
int32_t asteroid_stream_recv(asteroid_stream_t *stream, void *buffer,
                             uint32_t capacity);
int32_t asteroid_stream_close(asteroid_stream_t *stream);

#ifdef __cplusplus
}
#endif

#endif
