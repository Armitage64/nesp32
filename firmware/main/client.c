/* One TCP connection to a server by name or address (nesp_hal_t's tcp_*),
 * for NESterm's telnet to a BBS.
 *
 * A service asks from the link's task, which may not wait: client_open only
 * leaves the order where this file's task finds it. The task looks the
 * name up, connects, and then carries the bytes between the socket and two
 * rings, which the hal's calls fill and empty under a lock.
 *
 * The task reads from the socket only as much as its ring has room for, so
 * a server that sends faster than the service takes is held back by TCP's
 * own window, as by a slow modem: nothing is dropped.
 */
#include "client.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"

#define CLIENT_STACK 6144
#define CLIENT_PRIORITY 5
#define CLIENT_CORE 0                  /* with Wi-Fi; the link has core 1 */
#define CONNECT_MS 15000
#define LOOK_MS 10                  /* how often the task looks, with nothing to do */
#define IN_RING 4096
#define OUT_RING 1024
#define HOST_MAX 128

static const char *TAG = "client";

typedef struct {
    uint8_t data[IN_RING];
    size_t from;
    size_t count;
} ring_t;

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
/* Under lock: */
static uint8_t state = NESP_TCP_NONE;
static char wanted_host[HOST_MAX];
static uint16_t wanted_port;
static bool ordered;                /* an open, or a close, waits for the task */
static uint32_t serial;             /* counts orders */
static ring_t in;                   /* from the server */
static uint8_t out[OUT_RING];       /* for it */
static size_t out_count;
static TaskHandle_t task;

static void set_state(uint32_t began, uint8_t to)
{
    portENTER_CRITICAL(&lock);
    if (serial == began) {
        state = to;
    }
    portEXIT_CRITICAL(&lock);
}

uint8_t client_state(void *ctx)
{
    (void)ctx;
    portENTER_CRITICAL(&lock);
    uint8_t now = state;
    portEXIT_CRITICAL(&lock);
    return now;
}

bool client_open(void *ctx, const char *host, uint16_t port)
{
    (void)ctx;
    if (task == NULL || strlen(host) == 0 || strlen(host) >= HOST_MAX || port == 0) {
        return false;
    }
    portENTER_CRITICAL(&lock);
    strcpy(wanted_host, host);
    wanted_port = port;
    state = NESP_TCP_CONNECTING;
    in.from = in.count = 0;
    out_count = 0;
    ordered = true;
    serial++;
    portEXIT_CRITICAL(&lock);
    xTaskNotifyGive(task);
    return true;
}

void client_close(void *ctx)
{
    (void)ctx;
    portENTER_CRITICAL(&lock);
    state = NESP_TCP_NONE;
    wanted_host[0] = '\0';
    in.from = in.count = 0;
    out_count = 0;
    ordered = true;
    serial++;
    portEXIT_CRITICAL(&lock);
    if (task != NULL) {
        xTaskNotifyGive(task);
    }
}

size_t client_send(void *ctx, const uint8_t *data, size_t len)
{
    (void)ctx;
    portENTER_CRITICAL(&lock);
    if (state != NESP_TCP_OPEN) {
        len = 0;
    }
    if (len > OUT_RING - out_count) {
        len = OUT_RING - out_count;
    }
    memcpy(out + out_count, data, len);
    out_count += len;
    portEXIT_CRITICAL(&lock);
    return len;
}

size_t client_recv(void *ctx, uint8_t *dest, size_t max)
{
    (void)ctx;
    portENTER_CRITICAL(&lock);
    size_t count = 0;
    while (count < max && in.count > 0) {
        dest[count++] = in.data[in.from];
        in.from = (in.from + 1) % IN_RING;
        in.count--;
    }
    portEXIT_CRITICAL(&lock);
    return count;
}

/* Look the name up and connect, giving up on a new order. -1 if not. */
static int connect_to(const char *host, uint16_t port, uint32_t began)
{
    char service[8];
    snprintf(service, sizeof(service), "%u", (unsigned)port);
    struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM};
    struct addrinfo *found = NULL;
    if (getaddrinfo(host, service, &hints, &found) != 0 || found == NULL) {
        ESP_LOGW(TAG, "%s: no such host", host);
        set_state(began, NESP_TCP_NO_HOST);
        return -1;
    }
    int sock = socket(found->ai_family, found->ai_socktype, found->ai_protocol);
    if (sock < 0) {
        freeaddrinfo(found);
        set_state(began, NESP_TCP_FAILED);
        return -1;
    }
    fcntl(sock, F_SETFL, fcntl(sock, F_GETFL, 0) | O_NONBLOCK);
    int result = connect(sock, found->ai_addr, found->ai_addrlen);
    freeaddrinfo(found);
    if (result != 0 && errno != EINPROGRESS) {
        close(sock);
        set_state(began, NESP_TCP_FAILED);
        return -1;
    }
    for (int waited = 0; result != 0; waited += 100) {
        fd_set writable;
        FD_ZERO(&writable);
        FD_SET(sock, &writable);
        struct timeval wait = {.tv_sec = 0, .tv_usec = 100000};
        int ready = select(sock + 1, NULL, &writable, NULL, &wait);
        bool gone;
        portENTER_CRITICAL(&lock);
        gone = serial != began;
        portEXIT_CRITICAL(&lock);
        if (gone || waited >= CONNECT_MS || ready < 0) {
            close(sock);
            if (!gone) {
                ESP_LOGW(TAG, "%s:%u: no answer", host, (unsigned)port);
            }
            set_state(began, NESP_TCP_FAILED);
            return -1;
        }
        if (ready > 0) {
            int error = 0;
            socklen_t size = sizeof(error);
            getsockopt(sock, SOL_SOCKET, SO_ERROR, &error, &size);
            if (error != 0) {
                ESP_LOGW(TAG, "%s:%u: refused (%d)", host, (unsigned)port, error);
                close(sock);
                set_state(began, NESP_TCP_FAILED);
                return -1;
            }
            result = 0;
        }
    }
    int on = 1;
    setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on));
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
    ESP_LOGI(TAG, "%s:%u: connected", host, (unsigned)port);
    set_state(began, NESP_TCP_OPEN);
    return sock;
}

/* Carry the bytes until the connection ends or another order comes. */
static void carry(int sock, uint32_t began)
{
    static uint8_t chunk[512];
    for (;;) {
        portENTER_CRITICAL(&lock);
        bool gone = serial != began;
        size_t room = IN_RING - in.count;
        size_t sending = out_count < sizeof(chunk) ? out_count : sizeof(chunk);
        memcpy(chunk, out, sending);
        portEXIT_CRITICAL(&lock);
        if (gone) {
            return;
        }
        if (sending > 0) {
            int sent = send(sock, chunk, sending, 0);
            if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                set_state(began, NESP_TCP_FAILED);
                return;
            }
            if (sent > 0) {
                portENTER_CRITICAL(&lock);
                if (serial == began) {
                    out_count -= (size_t)sent;
                    memmove(out, out + sent, out_count);
                }
                portEXIT_CRITICAL(&lock);
            }
        }
        fd_set readable;
        FD_ZERO(&readable);
        if (room > 0) {
            FD_SET(sock, &readable);
        }
        struct timeval wait = {.tv_sec = 0, .tv_usec = LOOK_MS * 1000};
        int ready = select(sock + 1, room > 0 ? &readable : NULL, NULL, NULL, &wait);
        if (ready <= 0 || room == 0) {
            if (room == 0) {
                vTaskDelay(pdMS_TO_TICKS(LOOK_MS));
            }
            continue;
        }
        int count = recv(sock, chunk, room < sizeof(chunk) ? room : sizeof(chunk), 0);
        if (count == 0) {
            ESP_LOGI(TAG, "closed by the server");
            set_state(began, NESP_TCP_CLOSED);
            return;
        }
        if (count < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            ESP_LOGW(TAG, "dropped (%d)", errno);
            set_state(began, NESP_TCP_FAILED);
            return;
        }
        portENTER_CRITICAL(&lock);
        if (serial == began) {
            for (int at = 0; at < count; at++) {
                in.data[(in.from + in.count) % IN_RING] = chunk[at];
                in.count++;
            }
        }
        portEXIT_CRITICAL(&lock);
    }
}

static void client_task(void *arg)
{
    (void)arg;
    static char host[HOST_MAX];
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        for (;;) {
            portENTER_CRITICAL(&lock);
            bool have = ordered;
            uint32_t began = serial;
            uint16_t port = wanted_port;
            strcpy(host, wanted_host);
            ordered = false;
            portEXIT_CRITICAL(&lock);
            if (!have) {
                break;
            }
            if (host[0] == '\0') {
                continue;                   /* a close: nothing is open now */
            }
            int sock = connect_to(host, port, began);
            if (sock >= 0) {
                carry(sock, began);
                shutdown(sock, SHUT_RDWR);
                close(sock);
            }
        }
    }
}

void client_start(void)
{
    xTaskCreatePinnedToCore(client_task, "client", CLIENT_STACK, NULL, CLIENT_PRIORITY, &task, CLIENT_CORE);
}

uint32_t client_stack_left(void)
{
    return task != NULL ? (uint32_t)uxTaskGetStackHighWaterMark(task) : 0;
}
