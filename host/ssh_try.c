/* nesp_ssh on this computer, for tests/test_ssh.py: one session to a server
 * on this computer, on a socket that does not block, as the nesp32's
 * connection task has it (firmware/main/client.c).
 *
 *   ssh_try PORT USER PASSWORD TERM COLUMNS ROWS KEY [SEND [RESIZE]]
 *
 * PASSWORD - for none: each prompt is then answered from SSH_TRY_ANSWERS
 * (comma between), and said as "echo 0|1" and "prompt <hex>".
 * KEY is the trusted key's SHA-256 in hex, or - for none. SEND is sent once
 * connected; RESIZE (COLUMNSxROWS) is asked for after it. It prints what
 * happened, a line each, for the test to read:
 *
 *   key <hex>          the server's key, once nesp_ssh has it
 *   connect <result>   0, or NESP_SSH_*'s
 *   data <hex>         bytes from the server
 *   end <result>       how the session ended
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "nesp_ssh.h"

#define LIMIT_MS 20000

/* wolfCrypt's seed (firmware/components/wolfssl/include/user_settings.h). */
int nesp_ssh_host_seed(unsigned char *out, unsigned int size);
int nesp_ssh_host_seed(unsigned char *out, unsigned int size)
{
    while (size > 0) {
        unsigned int part = size > 256 ? 256 : size;
        if (getentropy(out, part) != 0) {
            return -1;
        }
        out += part;
        size -= part;
    }
    return 0;
}

static long long now_ms(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (long long)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void print_hex(const char *what, const uint8_t *data, size_t len);

/* The person at the keyboard: the answers in SSH_TRY_ANSWERS, comma
 * between, one each time it is asked; none left, it gives up. */
static int ask(void *ctx, const char *prompt, bool echo, char *answer, size_t max)
{
    static int asked;
    (void)ctx;
    printf("echo %d\n", echo ? 1 : 0);
    print_hex("prompt", (const uint8_t *)prompt, strlen(prompt));
    const char *answers = getenv("SSH_TRY_ANSWERS");
    if (answers == NULL) {
        return -1;
    }
    for (int at = 0; at < asked && answers != NULL; at++) {
        answers = strchr(answers, ',');
        answers = answers != NULL ? answers + 1 : NULL;
    }
    asked++;
    if (answers == NULL) {
        return -1;
    }
    size_t len = strcspn(answers, ",");
    snprintf(answer, max, "%.*s", (int)len, answers);
    return 0;
}

static void print_hex(const char *what, const uint8_t *data, size_t len)
{
    printf("%s ", what);
    for (size_t at = 0; at < len; at++) {
        printf("%02x", data[at]);
    }
    printf("\n");
    fflush(stdout);
}

static void wait_for(int sock)
{
    struct pollfd ready = {.fd = sock, .events = POLLIN};
    poll(&ready, 1, 20);
}

int main(int argc, char **argv)
{
    if (argc < 8) {
        fprintf(stderr, "ssh_try PORT USER PASSWORD TERM COLUMNS ROWS KEY [SEND [RESIZE]]\n");
        return 2;
    }
    nesp_ssh_login_t login = {0};
    snprintf(login.user, sizeof(login.user), "%s", argv[2]);
    if (strcmp(argv[3], "-") != 0) {
        snprintf(login.password, sizeof(login.password), "%s", argv[3]);
    }
    login.ask = ask;
    snprintf(login.term, sizeof(login.term), "%s", argv[4]);
    login.columns = (uint8_t)atoi(argv[5]);
    login.rows = (uint8_t)atoi(argv[6]);
    if (strcmp(argv[7], "-") != 0) {
        login.known = true;
        for (int at = 0; at < NESP_SSH_KEY_SIZE; at++) {
            unsigned value;
            sscanf(argv[7] + 2 * at, "%2x", &value);
            login.key[at] = (uint8_t)value;
        }
    }
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in address = {.sin_family = AF_INET,
                                  .sin_port = htons((uint16_t)atoi(argv[1]))};
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(sock, (struct sockaddr *)&address, sizeof(address)) != 0) {
        perror("connect");
        return 1;
    }
    fcntl(sock, F_SETFL, fcntl(sock, F_GETFL, 0) | O_NONBLOCK);
    nesp_ssh_t *ssh = nesp_ssh_new(sock, &login);
    if (ssh == NULL) {
        printf("connect new-failed\n");
        return 1;
    }
    long long until = now_ms() + LIMIT_MS;
    int result;
    while ((result = nesp_ssh_connect(ssh)) == NESP_SSH_AGAIN && now_ms() < until) {
        wait_for(sock);
    }
    uint8_t key[NESP_SSH_KEY_SIZE];
    if (nesp_ssh_key(ssh, key)) {
        print_hex("key", key, sizeof(key));
    }
    char algorithms[112];
    nesp_ssh_algorithms(ssh, algorithms, sizeof(algorithms));
    if (algorithms[0] != '\0') {
        printf("algorithms %s\n", algorithms);
    }
    printf("connect %d\n", result);
    fflush(stdout);
    if (result != 0) {
        nesp_ssh_free(ssh);
        close(sock);
        return 0;
    }
    const char *send = argc > 8 ? argv[8] : "";
    size_t sent = 0, len = strlen(send);
    bool resized = argc <= 9;
    uint8_t chunk[512];
    int end = 0;
    while (now_ms() < until) {
        if (sent < len) {
            int took = nesp_ssh_send(ssh, (const uint8_t *)send + sent, len - sent);
            if (took < 0) {
                end = took;
                break;
            }
            sent += (size_t)took;
        } else if (!resized) {
            unsigned columns, rows;
            sscanf(argv[9], "%ux%u", &columns, &rows);
            nesp_ssh_resize(ssh, (uint8_t)columns, (uint8_t)rows);
            resized = true;
        }
        int got = nesp_ssh_recv(ssh, chunk, sizeof(chunk));
        if (got > 0) {
            print_hex("data", chunk, (size_t)got);
        } else if (got < 0) {
            end = got;
            break;
        } else {
            wait_for(sock);
        }
    }
    printf("end %d\n", end);
    nesp_ssh_free(ssh);
    close(sock);
    return 0;
}
