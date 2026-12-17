/* wolfCrypt as NESterm's SSH client needs it (nesp_ssh, wolfSSH): no TLS,
 * no files, the algorithms an SSH server of today offers and those an
 * older BBS's may, and nothing more. The same settings build on a
 * computer for the tests (tests/test_ssh.py); what is the ESP32's alone is
 * under ESP_PLATFORM.
 *
 * Measured on a StickS3 (ESP-IDF 5.5.5 and 6.0.3, 2026-12-15): wolfCrypt
 * so is about 114 KB of the image, wolfSSH about 56 KB. */
#ifndef NESP_WOLFSSL_USER_SETTINGS_H
#define NESP_WOLFSSL_USER_SETTINGS_H

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#define WOLFSSL_ESPIDF
#define WOLFSSL_ESP32
/* In software: the chip's SHA, AES and big-number units are mbedTLS's
 * (HTTPS) too, and sharing them wants care. */
#define NO_ESP32_CRYPT
#define NO_WOLFSSL_ESP32_CRYPT_HASH
#define NO_WOLFSSL_ESP32_CRYPT_AES
#define NO_WOLFSSL_ESP32_CRYPT_RSA_PRI

/* Memory from PSRAM, as mbedTLS's is (sdkconfig.defaults.esp32s3): the
 * chip's own RAM has some 25 KB free with a keyboard connected. */
#include "esp_heap_caps.h"
#define XMALLOC_OVERRIDE
#define NO_WOLFSSL_MEMORY
#define XMALLOC(s, h, t) ((void)(h), (void)(t), \
    heap_caps_malloc_prefer((s), 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_DEFAULT))
#define XFREE(p, h, t) do { (void)(h); (void)(t); heap_caps_free(p); } while (0)
#define XREALLOC(p, n, h, t) ((void)(h), (void)(t), \
    heap_caps_realloc_prefer((p), (n), 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_DEFAULT))
/* The seed: esp_random(), from the radio's noise while Wi-Fi is on (it is,
 * for there to be a connection). */
#else
/* On a computer, with no files for /dev/urandom: getentropy(). */
int nesp_ssh_host_seed(unsigned char *out, unsigned int size);
#define CUSTOM_RAND_GENERATE_SEED nesp_ssh_host_seed
#endif

#define WOLFCRYPT_ONLY
#define WOLFSSL_WOLFSSH
#define WOLFSSL_PUBLIC_MP
#ifndef NO_FILESYSTEM
#define NO_FILESYSTEM
#endif
#define NO_WRITEV
#define WOLFSSL_SMALL_STACK
#define WOLFSSL_NO_SOCK
#define HAVE_HASHDRBG

/* Big numbers: the generic SP int, small, and constant in time. */
#define WOLFSSL_SP_MATH_ALL
#define WOLFSSL_SP_SMALL
#define SP_INT_BITS 4096            /* RSA host keys of 4096, DH group 16 */
#define TFM_TIMING_RESISTANT
#define ECC_TIMING_RESISTANT
#define WC_RSA_BLINDING

/* Key exchange and host keys: curve25519, the NIST curves, and DH (some
 * 3 KB, for older servers: OpenSSH 10 no longer offers it). */
#define HAVE_ECC
#define ECC_SHAMIR
#define ECC_USER_CURVES
#define HAVE_ECC384
#define HAVE_ECC521
#define HAVE_CURVE25519
#define CURVE25519_SMALL            /* on Xtensa wolfSSL takes the small ones anyway */
#define HAVE_ED25519
#define ED25519_SMALL
#define WOLFSSL_ED25519_STREAMING_VERIFY    /* without it wolfSSH has no ssh-ed25519 */
#define WOLFSSL_SHA512
#define WOLFSSL_SHA384
/* RSA host keys (rsa-sha2-256 and -512) are checked, never made. */
#define WC_RSA_PSS
#define RSA_LOW_MEM

/* Ciphers and MACs. */
#define HAVE_AESGCM
#define GCM_SMALL
#define WOLFSSL_AES_COUNTER
#define WOLFSSL_AES_DIRECT

#define NO_DSA
#define NO_RC4
#define NO_MD4
#define NO_DES3
#define NO_PSK
#define NO_OLD_TLS
#define NO_PWDBASED
#define NO_PKCS12
#define NO_PKCS8
#define NO_SESSION_CACHE
#define WOLFSSL_NO_SHAKE128
#define WOLFSSL_NO_SHAKE256

#endif
