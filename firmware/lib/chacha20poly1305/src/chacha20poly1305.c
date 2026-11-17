/**
 * @file chacha20poly1305.c
 * @brief ChaCha20-Poly1305 AEAD construction, RFC 8439 section 2.8.
 */
#include "chacha20poly1305.h"

#include <string.h>

static const uint8_t ZERO_PAD[16] = {0};

static void store64_le(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; i++) {
        p[i] = (uint8_t)(v >> (8 * i));
    }
}

/* Derive the one-time Poly1305 key: first 32 bytes of ChaCha20 block 0. */
static void poly_key_gen(const uint8_t key[32], const uint8_t nonce[12],
                         uint8_t otk[32])
{
    uint8_t block[CHACHA20_BLOCK_SIZE];
    chacha20_block(key, 0, nonce, block);
    memcpy(otk, block, 32);
    memset(block, 0, sizeof(block));
}

/* tag = Poly1305(otk, aad || pad16 || ct || pad16 || len(aad) || len(ct)) */
static void compute_tag(const uint8_t otk[32], const uint8_t *aad,
                        size_t aad_len, const uint8_t *ct, size_t len,
                        uint8_t tag[16])
{
    poly1305_ctx ctx;
    uint8_t lengths[16];

    poly1305_init(&ctx, otk);

    if (aad_len) {
        poly1305_update(&ctx, aad, aad_len);
        if (aad_len % 16) {
            poly1305_update(&ctx, ZERO_PAD, 16 - (aad_len % 16));
        }
    }

    if (len) {
        poly1305_update(&ctx, ct, len);
        if (len % 16) {
            poly1305_update(&ctx, ZERO_PAD, 16 - (len % 16));
        }
    }

    store64_le(lengths, (uint64_t)aad_len);
    store64_le(lengths + 8, (uint64_t)len);
    poly1305_update(&ctx, lengths, sizeof(lengths));

    poly1305_finish(&ctx, tag);
}

void chacha20poly1305_encrypt(const uint8_t key[CHACHA20POLY1305_KEY_SIZE],
                              const uint8_t nonce[CHACHA20POLY1305_NONCE_SIZE],
                              const uint8_t *aad, size_t aad_len,
                              const uint8_t *pt, size_t len,
                              uint8_t *ct, uint8_t tag[CHACHA20POLY1305_TAG_SIZE])
{
    uint8_t otk[32];
    poly_key_gen(key, nonce, otk);

    /* Payload encryption starts at block counter 1 (block 0 made the otk). */
    chacha20_xor(key, 1, nonce, pt, ct, len);

    compute_tag(otk, aad, aad_len, ct, len, tag);
    memset(otk, 0, sizeof(otk));
}

int chacha20poly1305_decrypt(const uint8_t key[CHACHA20POLY1305_KEY_SIZE],
                             const uint8_t nonce[CHACHA20POLY1305_NONCE_SIZE],
                             const uint8_t *aad, size_t aad_len,
                             const uint8_t *ct, size_t len,
                             const uint8_t tag[CHACHA20POLY1305_TAG_SIZE],
                             uint8_t *pt)
{
    uint8_t otk[32];
    uint8_t expected[16];

    poly_key_gen(key, nonce, otk);
    compute_tag(otk, aad, aad_len, ct, len, expected);
    memset(otk, 0, sizeof(otk));

    /* Constant-time comparison: always look at all 16 bytes so the time
     * taken does not reveal how many bytes of a forged tag were correct. */
    uint8_t diff = 0;
    for (int i = 0; i < 16; i++) {
        diff |= (uint8_t)(expected[i] ^ tag[i]);
    }
    memset(expected, 0, sizeof(expected));

    if (diff != 0) {
        if (len) {
            memset(pt, 0, len);
        }
        return -1;
    }

    chacha20_xor(key, 1, nonce, ct, pt, len);
    return 0;
}
