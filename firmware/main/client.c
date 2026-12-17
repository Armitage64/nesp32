/* One TCP connection to a server by name or address (nesp_hal_t's tcp_*),
 * for NESterm's telnet to a BBS; or, on a board with SSH (NESP_SSH, the
 * S3's), an SSH session on it (nesp_hal_t's ssh_*).
 *
 * A service asks from the link's task, which may not wait: client_open only
 * leaves the order where this file's task finds it. The task looks the
 * name up, connects, logs in if it is SSH, and then carries the bytes
 * between the socket (or the session) and two rings, which the hal's calls
 * fill and empty under a lock.
 *
 * The task reads from the socket only as much as its ring has room for, so
 * a server that sends faster than the service takes is held back by TCP's
 * own window, as by a slow modem: nothing is dropped. SSH's own window,
 * which the session keeps small, holds it back the same way.
 *
 * With SSH the task's stack is in PSRAM: a key exchange wants some 16 KB,
 * and the chip's own RAM has some 25 KB free with a keyboard connected. A
 * task with its stack there must never write the flash, and this one does
 * not.
 */
#include "client.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#if NESP_SSH
#include "nesp_ssh.h"
#endif

#if NESP_SSH
#define CLIENT_STACK 16384
#else
#define CLIENT_STACK 6144
#endif
#define CLIENT_PRIORITY 5
#define CLIENT_CORE 0                  /* with Wi-Fi; the link has core 1 */
#define CONNECT_MS 15000
#define LOGIN_MS 30000              /* the key exchange, and the login with no one asked */
#define ASK_MS 180000               /* the most a person may take to answer a prompt */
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
#if NESP_SSH
static bool wanted_ssh;
static nesp_term_login_t wanted_login;  /* wiped as soon as the task has it */
static bool have_key;
static uint8_t server_key[NESP_TERM_KEY_SIZE];
static bool resize_waits;
static uint8_t resize_columns, resize_rows;
/* A prompt of the server's, waiting for the person's answer (client_ask). */
static bool prompt_new;
static bool prompt_echo;
static char prompt_text[NESP_TERM_PROMPT_MAX];
static bool answer_ready;
static char answer_text[NESP_TERM_PASSWORD_MAX];   /* wiped as soon as the task has it */
#endif

#if NESP_SSH
/* Memory that held a password, cleared where the compiler cannot leave it out. */
static void wipe(void *data, size_t len)
{
    volatile uint8_t *at = data;
    while (len-- > 0) {
        *at++ = 0;
    }
}
#endif

static void set_state(uint32_t began, uint8_t to)
{
    portENTER_CRITICAL(&lock);
    if (serial == began) {
        state = to;
    }
    portEXIT_CRITICAL(&lock);
}

static bool gone_since(uint32_t began)
{
    portENTER_CRITICAL(&lock);
    bool gone = serial != began;
    portEXIT_CRITICAL(&lock);
    return gone;
}

uint8_t client_state(void *ctx)
{
    (void)ctx;
    portENTER_CRITICAL(&lock);
    uint8_t now = state;
    portEXIT_CRITICAL(&lock);
    return now;
}

/* An order for the task, under lock: what is common to opening and closing. */
static void order_locked(void)
{
    in.from = in.count = 0;
    out_count = 0;
    ordered = true;
    serial++;
#if NESP_SSH
    wanted_ssh = false;
    wipe(&wanted_login, sizeof(wanted_login));
    have_key = false;
    resize_waits = false;
    prompt_new = false;
    answer_ready = false;
    wipe(answer_text, sizeof(answer_text));
#endif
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
    order_locked();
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
    order_locked();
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

#if NESP_SSH
bool client_ssh_open(void *ctx, const char *host, uint16_t port, const nesp_term_login_t *login)
{
    (void)ctx;
    if (task == NULL || strlen(host) == 0 || strlen(host) >= HOST_MAX || port == 0) {
        return false;
    }
    portENTER_CRITICAL(&lock);
    strcpy(wanted_host, host);
    wanted_port = port;
    state = NESP_TCP_CONNECTING;
    order_locked();
    wanted_ssh = true;
    wanted_login = *login;
    portEXIT_CRITICAL(&lock);
    xTaskNotifyGive(task);
    return true;
}

bool client_ssh_key(void *ctx, uint8_t *key)
{
    (void)ctx;
    portENTER_CRITICAL(&lock);
    bool have = have_key;
    if (have) {
        memcpy(key, server_key, sizeof(server_key));
    }
    portEXIT_CRITICAL(&lock);
    return have;
}

bool client_ssh_prompt(void *ctx, char *dest, size_t max, bool *echo)
{
    (void)ctx;
    portENTER_CRITICAL(&lock);
    bool have = prompt_new;
    if (have) {
        snprintf(dest, max, "%s", prompt_text);
        *echo = prompt_echo;
        prompt_new = false;
    }
    portEXIT_CRITICAL(&lock);
    return have;
}

void client_ssh_answer(void *ctx, const char *answer)
{
    (void)ctx;
    portENTER_CRITICAL(&lock);
    snprintf(answer_text, sizeof(answer_text), "%s", answer);
    answer_ready = true;
    portEXIT_CRITICAL(&lock);
}

void client_ssh_resize(void *ctx, uint8_t columns, uint8_t rows)
{
    (void)ctx;
    portENTER_CRITICAL(&lock);
    resize_waits = true;
    resize_columns = columns;
    resize_rows = rows;
    portEXIT_CRITICAL(&lock);
}
#endif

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
        bool gone = gone_since(began);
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
    return sock;
}

/* Room in the ring, and what waits to go: up to a chunk of it, into chunk. */
static bool pending(uint32_t began, uint8_t *chunk, size_t size, size_t *room, size_t *sending)
{
    portENTER_CRITICAL(&lock);
    bool gone = serial != began;
    *room = IN_RING - in.count;
    *sending = out_count < size ? out_count : size;
    memcpy(chunk, out, *sending);
    portEXIT_CRITICAL(&lock);
    return !gone;
}

/* Sent: out's first count bytes taken out. */
static void sent_out(uint32_t began, size_t count)
{
    portENTER_CRITICAL(&lock);
    if (serial == began) {
        out_count -= count;
        memmove(out, out + count, out_count);
    }
    portEXIT_CRITICAL(&lock);
}

/* Come: into the ring, which had room for them. */
static void came_in(uint32_t began, const uint8_t *data, size_t count)
{
    portENTER_CRITICAL(&lock);
    if (serial == began) {
        for (size_t at = 0; at < count; at++) {
            in.data[(in.from + in.count) % IN_RING] = data[at];
            in.count++;
        }
    }
    portEXIT_CRITICAL(&lock);
}

/* Carry the bytes until the connection ends or another order comes. */
static void carry(int sock, uint32_t began)
{
    static uint8_t chunk[512];
    for (;;) {
        size_t room, sending;
        if (!pending(began, chunk, sizeof(chunk), &room, &sending)) {
            return;
        }
        if (sending > 0) {
            int sent = send(sock, chunk, sending, 0);
            if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                set_state(began, NESP_TCP_FAILED);
                return;
            }
            if (sent > 0) {
                sent_out(began, (size_t)sent);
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
        came_in(began, chunk, (size_t)count);
    }
}

#if NESP_SSH
/* Wait for the socket to have something to read, or LOOK_MS. */
static void look(int sock, bool reading)
{
    fd_set readable;
    FD_ZERO(&readable);
    if (reading) {
        FD_SET(sock, &readable);
    }
    struct timeval wait = {.tv_sec = 0, .tv_usec = LOOK_MS * 1000};
    if (reading) {
        select(sock + 1, &readable, NULL, NULL, &wait);
    } else {
        vTaskDelay(pdMS_TO_TICKS(LOOK_MS));
    }
}

static void keep_key(uint32_t began, nesp_ssh_t *ssh)
{
    uint8_t key[NESP_TERM_KEY_SIZE];
    if (!nesp_ssh_key(ssh, key)) {
        return;
    }
    portENTER_CRITICAL(&lock);
    if (serial == began) {
        memcpy(server_key, key, sizeof(key));
        have_key = true;
    }
    portEXIT_CRITICAL(&lock);
    ESP_LOGI(TAG, "the server's key: %02x%02x%02x%02x...", key[0], key[1], key[2], key[3]);
}

/* A prompt of the server's, put to the person at the terminal (term.c asks
 * it, through the hal's ssh_prompt and ssh_answer): this task waits, in
 * nesp_ssh_connect, until it is answered, the call is hung up, or ASK_MS. */
static uint32_t asking;             /* the order the session is of */
static int64_t login_began;         /* when the key exchange began */
static int64_t asked_ms;            /* the time spent waiting for answers */
static bool asked;                  /* a prompt has been: the key exchange was over */

static int client_ask(void *ctx, const char *prompt, bool echo, char *answer, size_t max)
{
    (void)ctx;
    int64_t began_at = esp_timer_get_time();
    if (!asked) {
        /* The first prompt comes once the keys are agreed and the server's
         * signature checked: the key exchange's time, and the login's first
         * round trips. (ESP-IDF's printf here has no %lld: 32 bits.) */
        asked = true;
        ESP_LOGI(TAG, "the key exchange took %lu ms",
                 (unsigned long)((began_at - login_began) / 1000));
    }
    portENTER_CRITICAL(&lock);
    bool ours = serial == asking;
    if (ours) {
        snprintf(prompt_text, sizeof(prompt_text), "%s", prompt);
        prompt_echo = echo;
        prompt_new = true;
        answer_ready = false;
    }
    portEXIT_CRITICAL(&lock);
    int result = -1;
    while (ours && esp_timer_get_time() - began_at < ASK_MS * 1000LL) {
        vTaskDelay(pdMS_TO_TICKS(LOOK_MS * 5));
        portENTER_CRITICAL(&lock);
        ours = serial == asking;
        bool ready = ours && answer_ready;
        if (ready) {
            snprintf(answer, max, "%s", answer_text);
            wipe(answer_text, sizeof(answer_text));
            answer_ready = false;
        }
        portEXIT_CRITICAL(&lock);
        if (ready) {
            result = 0;
            break;
        }
    }
    asked_ms += (esp_timer_get_time() - began_at) / 1000;
    return result;
}

/* The key exchange and the login, giving up on a new order. */
static bool log_in(nesp_ssh_t *ssh, int sock, uint32_t began)
{
    int64_t began_at = esp_timer_get_time();
    login_began = began_at;
    asked_ms = 0;
    asked = false;
    int result;
    while ((result = nesp_ssh_connect(ssh)) == NESP_SSH_AGAIN) {
        if (gone_since(began)) {
            return false;
        }
        /* The time taken, not counting the person's at the prompts. */
        if ((esp_timer_get_time() - began_at) / 1000 - asked_ms > LOGIN_MS) {
            ESP_LOGW(TAG, "no login after %d s", LOGIN_MS / 1000);
            set_state(began, NESP_TCP_SSH_FAILED);
            return false;
        }
        look(sock, true);
    }
    keep_key(began, ssh);
    char algorithms[112];
    nesp_ssh_algorithms(ssh, algorithms, sizeof(algorithms));
    if (algorithms[0] != '\0') {
        ESP_LOGI(TAG, "agreed: %s", algorithms);
    }
    switch (result) {
    case 0:
        ESP_LOGI(TAG, "logged in in %lu ms (%lu of them asking); the stack's least free %lu "
                 "bytes", (unsigned long)((esp_timer_get_time() - began_at) / 1000),
                 (unsigned long)asked_ms, (unsigned long)uxTaskGetStackHighWaterMark(NULL));
        set_state(began, NESP_TCP_OPEN);
        return true;
    case NESP_SSH_KEY_CHANGED:
        ESP_LOGW(TAG, "the server's key is not the one trusted");
        set_state(began, NESP_TCP_KEY_CHANGED);
        return false;
    case NESP_SSH_LOGIN_FAILED:
        ESP_LOGW(TAG, "login refused");
        set_state(began, NESP_TCP_LOGIN_FAILED);
        return false;
    default:
        ESP_LOGW(TAG, "the session failed (%d)", result);
        set_state(began, NESP_TCP_SSH_FAILED);
        return false;
    }
}

/* Carry the terminal's bytes through the session, as carry() does the socket's. */
static void carry_ssh(nesp_ssh_t *ssh, int sock, uint32_t began)
{
    static uint8_t chunk[512];
    for (;;) {
        size_t room, sending;
        if (!pending(began, chunk, sizeof(chunk), &room, &sending)) {
            return;
        }
        portENTER_CRITICAL(&lock);
        bool resize = resize_waits;
        uint8_t columns = resize_columns, rows = resize_rows;
        resize_waits = false;
        portEXIT_CRITICAL(&lock);
        if (resize) {
            nesp_ssh_resize(ssh, columns, rows);
        }
        if (sending > 0) {
            int sent = nesp_ssh_send(ssh, chunk, sending);
            if (sent < 0) {
                set_state(began, sent == NESP_SSH_CLOSED ? NESP_TCP_CLOSED : NESP_TCP_FAILED);
                return;
            }
            sent_out(began, (size_t)sent);
        }
        /* Read even when the socket has nothing: the session may have
         * bytes it took off it before. */
        int count = 0;
        if (room > 0) {
            count = nesp_ssh_recv(ssh, chunk, room < sizeof(chunk) ? room : sizeof(chunk));
            if (count == NESP_SSH_CLOSED) {
                ESP_LOGI(TAG, "closed by the server");
                set_state(began, NESP_TCP_CLOSED);
                return;
            }
            if (count < 0) {
                ESP_LOGW(TAG, "the session dropped (%d)", count);
                set_state(began, NESP_TCP_FAILED);
                return;
            }
            came_in(began, chunk, (size_t)count);
        }
        if (count == 0) {
            look(sock, room > 0);
        }
    }
}

/* An SSH session on the socket connected, from the login to its end. */
static void session(int sock, uint32_t began)
{
    static nesp_term_login_t login;
    portENTER_CRITICAL(&lock);
    bool ours = serial == began;
    login = wanted_login;
    wipe(&wanted_login, sizeof(wanted_login));
    portEXIT_CRITICAL(&lock);
    if (!ours) {
        wipe(&login, sizeof(login));
        return;
    }
    nesp_ssh_login_t to = {0};
    snprintf(to.user, sizeof(to.user), "%s", login.user);
    to.ask = client_ask;
    asking = began;
    snprintf(to.term, sizeof(to.term), "%s", login.term);
    to.columns = login.columns;
    to.rows = login.rows;
    to.known = login.known;
    memcpy(to.key, login.key, sizeof(to.key));
    wipe(&login, sizeof(login));
    nesp_ssh_t *ssh = nesp_ssh_new(sock, &to);
    wipe(&to, sizeof(to));
    if (ssh == NULL) {
        ESP_LOGE(TAG, "no memory for the session");
        set_state(began, NESP_TCP_SSH_FAILED);
        return;
    }
    if (log_in(ssh, sock, began)) {
        carry_ssh(ssh, sock, began);
    }
    nesp_ssh_free(ssh);
}
#endif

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
#if NESP_SSH
            bool ssh = wanted_ssh;
#endif
            ordered = false;
            portEXIT_CRITICAL(&lock);
            if (!have) {
                break;
            }
            if (host[0] == '\0') {
                continue;                   /* a close: nothing is open now */
            }
            int sock = connect_to(host, port, began);
            if (sock < 0) {
                continue;
            }
#if NESP_SSH
            if (ssh) {
                session(sock, began);
            } else
#endif
            {
                set_state(began, NESP_TCP_OPEN);
                carry(sock, began);
            }
            shutdown(sock, SHUT_RDWR);
            close(sock);
        }
    }
}

void client_start(void)
{
#if NESP_SSH
    xTaskCreatePinnedToCoreWithCaps(client_task, "client", CLIENT_STACK, NULL, CLIENT_PRIORITY,
                                    &task, CLIENT_CORE, MALLOC_CAP_SPIRAM);
#else
    xTaskCreatePinnedToCore(client_task, "client", CLIENT_STACK, NULL, CLIENT_PRIORITY, &task,
                            CLIENT_CORE);
#endif
}

uint32_t client_stack_left(void)
{
    return task != NULL ? (uint32_t)uxTaskGetStackHighWaterMark(task) : 0;
}
