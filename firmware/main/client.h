/* One TCP connection to a server by name or address, for the services
 * (nesp_hal_t's tcp_*): NESterm's to a BBS. */
#ifndef CLIENT_H
#define CLIENT_H

#include "nesp_services.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Start the task that makes the connection and carries its bytes. */
void client_start(void);

/* nesp_hal_t's tcp_*: none of them waits. */
uint8_t client_state(void *ctx);
bool client_open(void *ctx, const char *host, uint16_t port);
void client_close(void *ctx);
size_t client_send(void *ctx, const uint8_t *data, size_t len);
size_t client_recv(void *ctx, uint8_t *out, size_t max);

/* The least the task's stack has ever had free, in bytes. */
uint32_t client_stack_left(void);

#ifdef __cplusplus
}
#endif

#endif
