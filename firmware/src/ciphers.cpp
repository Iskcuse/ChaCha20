/**
 * @file ciphers.cpp
 * @brief Implementation of the common cipher interface.
 *
 * Own code : ChaCha20, ChaCha20-Poly1305 (lib/chacha20poly1305)
 * mbedTLS  : AES-128-CTR, AES-128-GCM (ESP32 AES hardware), ChaCha20-Poly1305
 *            (only if the Arduino core was built with MBEDTLS_CHACHAPOLY_C).
 */
#include "ciphers.h"

#include <Arduino.h>
#include <string.h>

#include "chacha20poly1305.h"
#include "mbedtls/aes.h"
#include "mbedtls/chachapoly.h"
#include "mbedtls/gcm.h"
#include "report.h"

#if __has_include("esp_random.h")
#include "esp_random.h"
#else
#include "esp_system.h"
#endif

/* Availability of the mbedTLS modes depends on how the core was configured. */
#if defined(MBEDTLS_CIPHER_MODE_CTR)
#define HAVE_AES_CTR 1
#else
#define HAVE_AES_CTR 0
#endif
#if defined(MBEDTLS_GCM_C)
#define HAVE_AES_GCM 1
#else
#define HAVE_AES_GCM 0
#endif
#if defined(MBEDTLS_CHACHAPOLY_C)
#define HAVE_MBEDTLS_CHACHAPOLY 1
#else
#define HAVE_MBEDTLS_CHACHAPOLY 0
#endif

namespace {

constexpr size_t NONCE_LEN = 12;
constexpr size_t TAG_LEN = 16;

const CipherInfo INFO[(size_t)CipherId::COUNT] = {
    /* name                  impl                                   aead   hw     overhead */
    {"plain",              "none (memcpy)",                         false, false, 0},
    {"chacha20",           "own C code, RFC 8439",                  false, false, NONCE_LEN},
    {"chacha20-poly1305",  "own C code, RFC 8439",                  true,  false, NONCE_LEN + TAG_LEN},
    {"mbedtls-chachapoly", "mbedTLS software",                      true,  false, NONCE_LEN + TAG_LEN},
    {"aes128-ctr",         "mbedTLS + ESP32 AES hardware",          false, true,  NONCE_LEN},
    {"aes128-gcm",         "mbedTLS + ESP32 AES hardware",          true,  true,  NONCE_LEN + TAG_LEN},
};

uint8_t s_chachaKey[32];
mbedtls_aes_context s_aes;
mbedtls_gcm_context s_gcm;
#if HAVE_MBEDTLS_CHACHAPOLY
mbedtls_chachapoly_context s_chachapoly;
#endif
bool s_ready = false;

/* Nonce = 4 random bytes chosen at boot | 64-bit message counter.
 * A nonce must NEVER repeat with the same key; the counter guarantees that
 * during one run and the random prefix makes a repeat after reboot unlikely. */
uint32_t s_noncePrefix = 0;
uint64_t s_nonceCounter = 0;

void nextNonce(uint8_t nonce[NONCE_LEN])
{
    const uint64_t c = s_nonceCounter++;
    memcpy(nonce, &s_noncePrefix, 4);
    for (int i = 0; i < 8; i++) {
        nonce[4 + i] = (uint8_t)(c >> (8 * i));
    }
}

#if HAVE_AES_CTR
void aesCtr(const uint8_t nonce[NONCE_LEN], const uint8_t *in, uint8_t *out, size_t len)
{
    uint8_t counterBlock[16];
    uint8_t streamBlock[16];
    size_t offset = 0;
    memcpy(counterBlock, nonce, NONCE_LEN);
    memset(counterBlock + NONCE_LEN, 0, 4);  // 32-bit big-endian block counter = 0
    mbedtls_aes_crypt_ctr(&s_aes, len, &offset, counterBlock, streamBlock, in, out);
}
#endif

}  // namespace

namespace ciphers {

bool begin(const uint8_t chachaKey[32], const uint8_t aesKey[16])
{
    memcpy(s_chachaKey, chachaKey, 32);
    s_noncePrefix = esp_random();
    s_nonceCounter = 0;

    mbedtls_aes_init(&s_aes);
    if (mbedtls_aes_setkey_enc(&s_aes, aesKey, 128) != 0) {
        return false;
    }

#if HAVE_AES_GCM
    mbedtls_gcm_init(&s_gcm);
    if (mbedtls_gcm_setkey(&s_gcm, MBEDTLS_CIPHER_ID_AES, aesKey, 128) != 0) {
        return false;
    }
#endif

#if HAVE_MBEDTLS_CHACHAPOLY
    mbedtls_chachapoly_init(&s_chachapoly);
    if (mbedtls_chachapoly_setkey(&s_chachapoly, chachaKey) != 0) {
        return false;
    }
#endif

    s_ready = true;
    return true;
}

bool available(CipherId id)
{
    switch (id) {
    case CipherId::PLAIN:
    case CipherId::CHACHA20:
    case CipherId::CHACHA20_POLY1305:
        return true;
    case CipherId::MBEDTLS_CHACHAPOLY:
        return HAVE_MBEDTLS_CHACHAPOLY;
    case CipherId::AES128_CTR:
        return HAVE_AES_CTR;
    case CipherId::AES128_GCM:
        return HAVE_AES_GCM;
    default:
        return false;
    }
}

const CipherInfo &info(CipherId id)
{
    return INFO[(size_t)id];
}

size_t seal(CipherId id, const uint8_t *aad, size_t aadLen,
            const uint8_t *in, size_t len, uint8_t *out)
{
    switch (id) {
    case CipherId::PLAIN:
        memcpy(out, in, len);
        return len;

    case CipherId::CHACHA20:
        nextNonce(out);
        chacha20_xor(s_chachaKey, 1, out, in, out + NONCE_LEN, len);
        return NONCE_LEN + len;

    case CipherId::CHACHA20_POLY1305:
        nextNonce(out);
        chacha20poly1305_encrypt(s_chachaKey, out, aad, aadLen, in, len,
                                 out + NONCE_LEN, out + NONCE_LEN + len);
        return NONCE_LEN + len + TAG_LEN;

#if HAVE_MBEDTLS_CHACHAPOLY
    case CipherId::MBEDTLS_CHACHAPOLY:
        nextNonce(out);
        mbedtls_chachapoly_encrypt_and_tag(&s_chachapoly, len, out, aad, aadLen, in,
                                           out + NONCE_LEN, out + NONCE_LEN + len);
        return NONCE_LEN + len + TAG_LEN;
#endif

#if HAVE_AES_CTR
    case CipherId::AES128_CTR:
        nextNonce(out);
        aesCtr(out, in, out + NONCE_LEN, len);
        return NONCE_LEN + len;
#endif

#if HAVE_AES_GCM
    case CipherId::AES128_GCM:
        nextNonce(out);
        mbedtls_gcm_crypt_and_tag(&s_gcm, MBEDTLS_GCM_ENCRYPT, len, out, NONCE_LEN,
                                  aad, aadLen, in, out + NONCE_LEN, TAG_LEN,
                                  out + NONCE_LEN + len);
        return NONCE_LEN + len + TAG_LEN;
#endif

    default:
        return 0;
    }
}

int open(CipherId id, const uint8_t *aad, size_t aadLen,
         const uint8_t *in, size_t inLen, uint8_t *out)
{
    const size_t overhead = INFO[(size_t)id].overhead;
    if (inLen < overhead) {
        return -1;
    }
    const size_t len = inLen - overhead;
    const uint8_t *nonce = in;
    const uint8_t *ct = in + NONCE_LEN;
    const uint8_t *tag = in + NONCE_LEN + len;

    switch (id) {
    case CipherId::PLAIN:
        memcpy(out, in, len);
        return (int)len;

    case CipherId::CHACHA20:
        chacha20_xor(s_chachaKey, 1, nonce, ct, out, len);
        return (int)len;

    case CipherId::CHACHA20_POLY1305:
        if (chacha20poly1305_decrypt(s_chachaKey, nonce, aad, aadLen, ct, len, tag, out) != 0) {
            return -1;
        }
        return (int)len;

#if HAVE_MBEDTLS_CHACHAPOLY
    case CipherId::MBEDTLS_CHACHAPOLY:
        if (mbedtls_chachapoly_auth_decrypt(&s_chachapoly, len, nonce, aad, aadLen, tag,
                                            ct, out) != 0) {
            return -1;
        }
        return (int)len;
#endif

#if HAVE_AES_CTR
    case CipherId::AES128_CTR:
        aesCtr(nonce, ct, out, len);
        return (int)len;
#endif

#if HAVE_AES_GCM
    case CipherId::AES128_GCM:
        if (mbedtls_gcm_auth_decrypt(&s_gcm, len, nonce, NONCE_LEN, aad, aadLen, tag,
                                     TAG_LEN, ct, out) != 0) {
            return -1;
        }
        return (int)len;
#endif

    default:
        return -1;
    }
}

bool selfTest()
{
    bool allOk = true;

    /* 1) Known answer: RFC 8439 section 2.8.2 (AEAD example). */
    static const char PT[] =
        "Ladies and Gentlemen of the class of '99: If I could offer you only one "
        "tip for the future, sunscreen would be it.";
    static const uint8_t AAD[12] = {0x50, 0x51, 0x52, 0x53, 0xc0, 0xc1,
                                    0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7};
    static const uint8_t NONCE[12] = {0x07, 0x00, 0x00, 0x00, 0x40, 0x41,
                                      0x42, 0x43, 0x44, 0x45, 0x46, 0x47};
    static const uint8_t EXPECTED_TAG[16] = {0x1a, 0xe1, 0x0b, 0x59, 0x4f, 0x09,
                                             0xe2, 0x6a, 0x7e, 0x90, 0x2e, 0xcb,
                                             0xd0, 0x60, 0x06, 0x91};
    uint8_t key[32];
    for (int i = 0; i < 32; i++) {
        key[i] = (uint8_t)(0x80 + i);
    }
    const size_t ptLen = sizeof(PT) - 1;  // without the terminating zero
    static uint8_t ct[sizeof(PT)];
    uint8_t tag[16];
    chacha20poly1305_encrypt(key, NONCE, AAD, sizeof(AAD), (const uint8_t *)PT, ptLen, ct, tag);
    const bool kat = memcmp(tag, EXPECTED_TAG, 16) == 0;
    report::line("SELFTEST,rfc8439_2.8.2,%s", kat ? "PASS" : "FAIL");
    allOk &= kat;

    /* 2) Round trip + tamper detection for every available mode. */
    static uint8_t msg[100], wire[100 + MAX_OVERHEAD], back[100 + MAX_OVERHEAD];
    static const char TOPIC[] = "selftest";
    for (size_t i = 0; i < sizeof(msg); i++) {
        msg[i] = (uint8_t)i;
    }
    for (size_t c = 0; c < (size_t)CipherId::COUNT; c++) {
        const CipherId id = (CipherId)c;
        if (!available(id)) {
            report::line("SELFTEST,%s,UNAVAILABLE", info(id).name);
            continue;
        }
        size_t n = seal(id, (const uint8_t *)TOPIC, strlen(TOPIC), msg, sizeof(msg), wire);
        bool ok = (n == sizeof(msg) + info(id).overhead);
        int m = open(id, (const uint8_t *)TOPIC, strlen(TOPIC), wire, n, back);
        ok &= (m == (int)sizeof(msg)) && memcmp(back, msg, sizeof(msg)) == 0;
        if (info(id).aead) {
            wire[n - 1] ^= 0x01;  // corrupt the tag -> must be rejected
            ok &= open(id, (const uint8_t *)TOPIC, strlen(TOPIC), wire, n, back) < 0;
        }
        report::line("SELFTEST,%s,%s", info(id).name, ok ? "PASS" : "FAIL");
        allOk &= ok;
    }
    return allOk;
}

}  // namespace ciphers
