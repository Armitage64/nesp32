/* NESterm's SSH client: one session on wolfSSH (nesp_ssh.h).
 *
 * The server's key is checked against the one trusted, if there is one; if
 * not, it is taken (trust on first use, as OpenSSH asks to) and the caller
 * keeps its SHA-256 for next time. The login is by password or by
 * keyboard-interactive. Each prompt of the server's is asked of whoever is
 * at the keyboard (the login's ask), as a terminal shows it; a password
 * given beforehand is the first answer instead (the tests'). A refusal is
 * asked again, NESP_SSH_TRIES times at most.
 *
 * The terminal's type goes to the server from the environment's TERM: with
 * no call of wolfSSH's to give it, that is where wolfSSH reads it
 * (firmware/components/wolfssh/nesp_wolfssh_port.h). Its size is told
 * after the login, wolfSSH having asked for 80 by 24.
 */
#include "nesp_ssh.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <wolfssh/ssh.h>
#include <wolfssl/wolfcrypt/hash.h>

/* The most of the server's terminal output held at once: the window the
 * server may send ahead of what is read, and the most in one packet. The
 * console draws a few hundred characters a second, so a small window costs
 * nothing, and keeps the session's buffers small. */
#define WINDOW 16384
#define PACKET 8192
#define ANSWERS 8                   /* a keyboard-interactive round's prompts, at most */

struct nesp_ssh {
    WOLFSSH_CTX *ctx;
    WOLFSSH *ssh;
    nesp_ssh_login_t login;
    uint8_t seen[NESP_SSH_KEY_SIZE];    /* the server's key, as the key exchange had it */
    bool have_seen;
    char key_type[24];                  /* its type, as the key names it: "ssh-ed25519" */
    bool key_changed;
    bool connected;
    bool resize_waits;
    uint8_t password_tries, keyboard_tries;
    bool preset_used;                   /* the password given has been an answer */
    char typed[ANSWERS][NESP_SSH_PASSWORD_MAX];     /* the answers, wiped once logged in */
    const uint8_t *answers[ANSWERS];
    word32 answer_sizes[ANSWERS];
};

static bool started;

/* Memory that held a secret, cleared where the compiler cannot leave it out. */
static void wipe(void *data, size_t len)
{
    volatile uint8_t *at = data;
    while (len-- > 0) {
        *at++ = 0;
    }
}

static int check_key(const byte *key, word32 size, void *ctx)
{
    nesp_ssh_t *session = ctx;
    if (wc_Sha256Hash(key, size, session->seen) != 0) {
        return -1;
    }
    session->have_seen = true;
    /* The key begins with its type, a string: a length of 4 bytes, then it. */
    if (size >= 4) {
        uint32_t len = (uint32_t)key[0] << 24 | (uint32_t)key[1] << 16
                       | (uint32_t)key[2] << 8 | key[3];
        if (len < sizeof(session->key_type) && len <= size - 4) {
            memcpy(session->key_type, key + 4, len);
            session->key_type[len] = '\0';
        }
    }
    if (session->login.known
        && memcmp(session->seen, session->login.key, sizeof(session->seen)) != 0) {
        session->key_changed = true;
        return -1;                  /* not the key trusted: no further */
    }
    return 0;
}

/* An answer for the server, into typed[slot]: the password given, the first
 * time, else what the person types. False: none (no way to ask, or given up). */
static bool answer(nesp_ssh_t *session, unsigned slot, const char *prompt, bool echo)
{
    char *out = session->typed[slot];
    if (session->login.password[0] != '\0' && !session->preset_used) {
        snprintf(out, NESP_SSH_PASSWORD_MAX, "%s", session->login.password);
        return true;
    }
    if (session->login.ask == NULL) {
        return false;
    }
    out[0] = '\0';
    if (session->login.ask(session->login.ask_ctx, prompt, echo, out,
                           NESP_SSH_PASSWORD_MAX) < 0) {
        wipe(out, NESP_SSH_PASSWORD_MAX);
        return false;
    }
    out[NESP_SSH_PASSWORD_MAX - 1] = '\0';
    return true;
}

/* A prompt of the server's, with the round's name and instruction before
 * the first, a line each, as OpenSSH shows them. wolfSSH's client gives
 * each prompt as a C string, with no lengths (promptLengths NULL). */
static void prompt_of(const WS_UserAuthData_Keyboard *keyboard, size_t at, char *out)
{
    size_t len = 0;
    out[0] = '\0';
    if (at == 0) {
        if (keyboard->promptNameSz > 0) {
            len += (size_t)snprintf(out + len, NESP_SSH_PROMPT_MAX - len, "%.*s\r\n",
                                    (int)keyboard->promptNameSz, keyboard->promptName);
        }
        if (keyboard->promptInstructionSz > 0 && len < NESP_SSH_PROMPT_MAX) {
            len += (size_t)snprintf(out + len, NESP_SSH_PROMPT_MAX - len, "%.*s\r\n",
                                    (int)keyboard->promptInstructionSz,
                                    keyboard->promptInstruction);
        }
    }
    const char *prompt = (const char *)keyboard->prompts[at];
    if (len < NESP_SSH_PROMPT_MAX && prompt != NULL) {
        size_t size = keyboard->promptLengths != NULL ? keyboard->promptLengths[at]
                                                      : strlen(prompt);
        snprintf(out + len, NESP_SSH_PROMPT_MAX - len, "%.*s", (int)size, prompt);
    }
}

static int user_auth(byte type, WS_UserAuthData *data, void *ctx)
{
    nesp_ssh_t *session = ctx;
    char prompt[NESP_SSH_PROMPT_MAX];
    switch (type) {
    case WOLFSSH_USERAUTH_PASSWORD:
        if (session->password_tries++ >= NESP_SSH_TRIES) {
            return WOLFSSH_USERAUTH_FAILURE;
        }
        snprintf(prompt, sizeof(prompt), "%.31s's password: ", session->login.user);
        if (!answer(session, 0, prompt, false)) {
            return WOLFSSH_USERAUTH_FAILURE;
        }
        session->preset_used = true;
        data->sf.password.password = (const byte *)session->typed[0];
        data->sf.password.passwordSz = (word32)strlen(session->typed[0]);
        return WOLFSSH_USERAUTH_SUCCESS;
#ifdef WOLFSSH_KEYBOARD_INTERACTIVE
    case WOLFSSH_USERAUTH_KEYBOARD_SETUP:
        return WOLFSSH_USERAUTH_SUCCESS;
    case WOLFSSH_USERAUTH_KEYBOARD: {
        WS_UserAuthData_Keyboard *keyboard = &data->sf.keyboard;
        size_t count = keyboard->promptCount;
        if (count > ANSWERS) {
            return WOLFSSH_USERAUTH_FAILURE;
        }
        /* A round with prompts is a try; one with none (servers send one
         * after the password is taken) only asks for an empty answer. */
        if (count > 0 && session->keyboard_tries++ >= NESP_SSH_TRIES) {
            return WOLFSSH_USERAUTH_FAILURE;
        }
        for (size_t at = 0; at < count; at++) {
            prompt_of(keyboard, at, prompt);
            bool echo = keyboard->promptEcho != NULL && keyboard->promptEcho[at];
            if (!answer(session, (unsigned)at, prompt, echo)) {
                return WOLFSSH_USERAUTH_FAILURE;
            }
            session->answers[at] = (const byte *)session->typed[at];
            session->answer_sizes[at] = (word32)strlen(session->typed[at]);
        }
        if (count > 0) {
            session->preset_used = true;
        }
        keyboard->responseCount = (word32)count;
        keyboard->responses = (byte **)session->answers;
        keyboard->responseLengths = session->answer_sizes;
        return WOLFSSH_USERAUTH_SUCCESS;
    }
#endif
    default:
        return WOLFSSH_USERAUTH_FAILURE;
    }
}

nesp_ssh_t *nesp_ssh_new(int sock, const nesp_ssh_login_t *login)
{
    if (!started) {
        if (wolfSSH_Init() != WS_SUCCESS) {
            return NULL;
        }
        started = true;
    }
    nesp_ssh_t *session = calloc(1, sizeof(*session));
    if (session == NULL) {
        return NULL;
    }
    session->login = *login;
    session->login.user[sizeof(session->login.user) - 1] = '\0';
    session->login.password[sizeof(session->login.password) - 1] = '\0';
    session->login.term[sizeof(session->login.term) - 1] = '\0';
    session->ctx = wolfSSH_CTX_new(WOLFSSH_ENDPOINT_CLIENT, NULL);
    if (session->ctx != NULL) {
        wolfSSH_CTX_SetPublicKeyCheck(session->ctx, check_key);
        wolfSSH_SetUserAuth(session->ctx, user_auth);
        wolfSSH_CTX_SetWindowPacketSize(session->ctx, WINDOW, PACKET);
        session->ssh = wolfSSH_new(session->ctx);
    }
    if (session->ssh == NULL
        || wolfSSH_SetUsername(session->ssh, session->login.user) != WS_SUCCESS
        || wolfSSH_SetChannelType(session->ssh, WOLFSSH_SESSION_TERMINAL, NULL, 0) != WS_SUCCESS
        || wolfSSH_set_fd(session->ssh, sock) != WS_SUCCESS) {
        nesp_ssh_free(session);
        return NULL;
    }
    wolfSSH_SetPublicKeyCheckCtx(session->ssh, session);
    wolfSSH_SetUserAuthCtx(session->ssh, session);
    return session;
}

/* What a call's failure means for the session. */
static int failure(nesp_ssh_t *session)
{
    int error = wolfSSH_get_error(session->ssh);
    switch (error) {
    case WS_WANT_READ:
    case WS_WANT_WRITE:
    case WS_REKEYING:
    case WS_WINDOW_FULL:
        return NESP_SSH_AGAIN;
    case WS_EOF:
    case WS_CHANNEL_CLOSED:
    case WS_DISCONNECT:
        return NESP_SSH_CLOSED;
    default:
        return NESP_SSH_FAILED;
    }
}

int nesp_ssh_connect(nesp_ssh_t *session)
{
    if (session->connected) {
        return 0;
    }
    /* wolfSSH reads the type as it asks for the terminal, in this call. */
    setenv("TERM", session->login.term[0] ? session->login.term : "dumb", 1);
    int result = wolfSSH_connect(session->ssh);
    if (result == WS_SUCCESS) {
        session->connected = true;
        wipe(session->login.password, sizeof(session->login.password));
        wipe(session->typed, sizeof(session->typed));
        session->resize_waits = session->login.columns != 80 || session->login.rows != 24;
        return 0;
    }
    int error = wolfSSH_get_error(session->ssh);
    if (error == WS_WANT_READ || error == WS_WANT_WRITE) {
        return NESP_SSH_AGAIN;
    }
    wipe(session->login.password, sizeof(session->login.password));
    wipe(session->typed, sizeof(session->typed));
    if (session->key_changed) {
        return NESP_SSH_KEY_CHANGED;
    }
    /* Refused, or hung up on after a try: the name or the password. */
    if (error == WS_USER_AUTH_E
        || session->password_tries > 0 || session->keyboard_tries > 0) {
        return NESP_SSH_LOGIN_FAILED;
    }
    return NESP_SSH_FAILED;
}

bool nesp_ssh_key(const nesp_ssh_t *session, uint8_t key[NESP_SSH_KEY_SIZE])
{
    /* A key seen is its signature's only once the login began (the key
     * exchange was over), or if it is one not trusted. */
    bool checked = session->connected || session->key_changed
                   || session->password_tries > 0 || session->keyboard_tries > 0;
    if (!session->have_seen || !checked) {
        return false;
    }
    memcpy(key, session->seen, NESP_SSH_KEY_SIZE);
    return true;
}

void nesp_ssh_algorithms(const nesp_ssh_t *session, char *out, size_t max)
{
    /* wolfSSH's words for them, not the protocol's names: "ECDH" with the
     * curve and the hash besides. Its Diffie-Hellman says "0-bit" once the
     * exchange is over, so only that it was Diffie-Hellman is kept. */
    char kex[64] = "", curve[24] = "", hash[24] = "", cipher[32] = "";
    out[0] = '\0';
    if (!session->have_seen) {
        return;
    }
    wolfSSH_GetText(session->ssh, WOLFSSH_TEXT_KEX_ALGO, kex, sizeof(kex));
    wolfSSH_GetText(session->ssh, WOLFSSH_TEXT_KEX_CURVE, curve, sizeof(curve));
    wolfSSH_GetText(session->ssh, WOLFSSH_TEXT_KEX_HASH, hash, sizeof(hash));
    wolfSSH_GetText(session->ssh, WOLFSSH_TEXT_CRYPTO_IN_CIPHER, cipher, sizeof(cipher));
    if (strstr(kex, "Diffie-Hellman") != NULL) {
        snprintf(kex, sizeof(kex), "%s", strstr(kex, "server") != NULL
                                         ? "Diffie-Hellman group exchange" : "Diffie-Hellman");
    }
    snprintf(out, max, "%s%s%s %s, %s, %s", kex, curve[0] ? " " : "", curve, hash,
             session->key_type, cipher);
}

/* A resize asked for and not yet sent, sent if it can be. */
static void resize_now(nesp_ssh_t *session)
{
    if (session->resize_waits
        && wolfSSH_ChangeTerminalSize(session->ssh, session->login.columns,
                                      session->login.rows, 0, 0) == WS_SUCCESS) {
        session->resize_waits = false;
    }
}

int nesp_ssh_send(nesp_ssh_t *session, const uint8_t *data, size_t len)
{
    if (!session->connected) {
        return NESP_SSH_FAILED;
    }
    if (len == 0) {
        return 0;
    }
    int sent = wolfSSH_stream_send(session->ssh, (byte *)data, (word32)len);
    if (sent >= 0) {
        return sent;
    }
    int result = failure(session);
    return result == NESP_SSH_AGAIN ? 0 : result;
}

int nesp_ssh_recv(nesp_ssh_t *session, uint8_t *out, size_t max)
{
    if (!session->connected) {
        return NESP_SSH_FAILED;
    }
    resize_now(session);
    if (max == 0) {
        return 0;
    }
    int got = wolfSSH_stream_read(session->ssh, out, (word32)max);
    if (got > 0) {
        return got;
    }
    int error = wolfSSH_get_error(session->ssh);
    if (error == WS_REKEYING) {
        wolfSSH_worker(session->ssh, NULL);     /* the new keys' exchange, carried on */
        return 0;
    }
    if (error == WS_EXTDATA) {
        /* stderr: with a terminal a shell's is on the terminal anyway. */
        got = wolfSSH_extended_data_read(session->ssh, out, (word32)max);
        return got > 0 ? got : 0;
    }
    int result = failure(session);
    return result == NESP_SSH_AGAIN ? 0 : result;
}

int nesp_ssh_resize(nesp_ssh_t *session, uint8_t columns, uint8_t rows)
{
    session->login.columns = columns;
    session->login.rows = rows;
    session->resize_waits = true;
    if (session->connected) {
        resize_now(session);
    }
    return 0;
}

void nesp_ssh_free(nesp_ssh_t *session)
{
    if (session == NULL) {
        return;
    }
    if (session->ssh != NULL) {
        if (session->connected) {
            wolfSSH_shutdown(session->ssh);     /* the server told, if the socket lets it */
        }
        wolfSSH_free(session->ssh);
    }
    if (session->ctx != NULL) {
        wolfSSH_CTX_free(session->ctx);
    }
    wipe(session, sizeof(*session));
    free(session);
}
