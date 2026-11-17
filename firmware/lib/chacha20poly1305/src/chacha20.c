/**
 * @file chacha20.c
 * @brief ChaCha20 stream cipher, RFC 8439.
 */
#include "chacha20.h"

#include <string.h>

/* Rotate a 32-bit word left by n bits. */
#define ROTL32(v, n) (((v) << (n)) | ((v) >> (32 - (n))))

/* The ChaCha quarter round (RFC 8439 section 2.1). */
#define QUARTER_ROUND(a, b, c, d)                  \
    do {                                           \
        a += b; d ^= a; d = ROTL32(d, 16);         \
        c += d; b ^= c; b = ROTL32(b, 12);         \
        a += b; d ^= a; d = ROTL32(d, 8);          \
        c += d; b ^= c; b = ROTL32(b, 7);          \
    } while (0)

/* Little-endian load/store helpers (byte-wise, so alignment does not matter). */
static inline uint32_t load32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void store32_le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v);
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

void chacha20_block(const uint8_t key[CHACHA20_KEY_SIZE], uint32_t counter,
                    const uint8_t nonce[CHACHA20_NONCE_SIZE],
                    uint8_t out[CHACHA20_BLOCK_SIZE])
{
    /* Initial state (RFC 8439 section 2.3):
     *   cccccccc  cccccccc  cccccccc  cccccccc   <- "expand 32-byte k"
     *   kkkkkkkk  kkkkkkkk  kkkkkkkk  kkkkkkkk   <- key
     *   kkkkkkkk  kkkkkkkk  kkkkkkkk  kkkkkkkk
     *   bbbbbbbb  nnnnnnnn  nnnnnnnn  nnnnnnnn   <- counter, nonce
     */
    uint32_t s[16];
    s[0] = 0x61707865u;
    s[1] = 0x3320646eu;
    s[2] = 0x79622d32u;
    s[3] = 0x6b206574u;
    for (int i = 0; i < 8; i++) {
        s[4 + i] = load32_le(key + 4 * i);
    }
    s[12] = counter;
    s[13] = load32_le(nonce + 0);
    s[14] = load32_le(nonce + 4);
    s[15] = load32_le(nonce + 8);

    uint32_t x[16];
    memcpy(x, s, sizeof(x));

    /* 20 rounds = 10 x (column round + diagonal round). */
    for (int i = 0; i < 10; i++) {
        QUARTER_ROUND(x[0], x[4], x[8],  x[12]);
        QUARTER_ROUND(x[1], x[5], x[9],  x[13]);
        QUARTER_ROUND(x[2], x[6], x[10], x[14]);
        QUARTER_ROUND(x[3], x[7], x[11], x[15]);
        QUARTER_ROUND(x[0], x[5], x[10], x[15]);
        QUARTER_ROUND(x[1], x[6], x[11], x[12]);
        QUARTER_ROUND(x[2], x[7], x[8],  x[13]);
        QUARTER_ROUND(x[3], x[4], x[9],  x[14]);
    }

    /* Add the original state and serialize little-endian. */
    for (int i = 0; i < 16; i++) {
        store32_le(out + 4 * i, x[i] + s[i]);
    }

    /* Do not leave key material on the stack. */
    memset(s, 0, sizeof(s));
    memset(x, 0, sizeof(x));
}

void chacha20_xor(const uint8_t key[CHACHA20_KEY_SIZE], uint32_t counter,
                  const uint8_t nonce[CHACHA20_NONCE_SIZE],
                  const uint8_t *in, uint8_t *out, size_t len)
{
    uint8_t ks[CHACHA20_BLOCK_SIZE];

    while (len > 0) {
        chacha20_block(key, counter, nonce, ks);
        counter++;

        size_t n = (len < CHACHA20_BLOCK_SIZE) ? len : CHACHA20_BLOCK_SIZE;
        for (size_t i = 0; i < n; i++) {
            out[i] = in[i] ^ ks[i];
        }
        in += n;
        out += n;
        len -= n;
    }

    memset(ks, 0, sizeof(ks));
}
