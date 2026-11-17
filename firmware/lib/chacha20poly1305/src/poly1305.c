/**
 * @file poly1305.c
 * @brief Poly1305 MAC, RFC 8439 section 2.5.
 *
 * The accumulator h and the key part r are kept as five 26-bit limbs so that
 * every limb product fits in 64 bits. Arithmetic is modulo p = 2^130 - 5.
 */
#include "poly1305.h"

#include <string.h>

#define MASK26 0x3ffffffu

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

void poly1305_init(poly1305_ctx *ctx, const uint8_t key[POLY1305_KEY_SIZE])
{
    /* r = first 16 bytes of the key, "clamped" as required by the spec
     * (some bits forced to zero), split into 26-bit limbs. */
    ctx->r[0] = (load32_le(&key[0])) & 0x3ffffffu;
    ctx->r[1] = (load32_le(&key[3]) >> 2) & 0x3ffff03u;
    ctx->r[2] = (load32_le(&key[6]) >> 4) & 0x3ffc0ffu;
    ctx->r[3] = (load32_le(&key[9]) >> 6) & 0x3f03fffu;
    ctx->r[4] = (load32_le(&key[12]) >> 8) & 0x00fffffu;

    /* h = 0 */
    memset(ctx->h, 0, sizeof(ctx->h));

    /* s = last 16 bytes of the key, added at the very end. */
    ctx->pad[0] = load32_le(&key[16]);
    ctx->pad[1] = load32_le(&key[20]);
    ctx->pad[2] = load32_le(&key[24]);
    ctx->pad[3] = load32_le(&key[28]);

    ctx->leftover = 0;
    ctx->final = 0;
}

/* Process whole 16-byte blocks: h = (h + block) * r  mod p */
static void poly1305_blocks(poly1305_ctx *ctx, const uint8_t *m, size_t bytes)
{
    /* Every full block gets a 1 bit appended (2^128). The final, padded
     * partial block already contains its 0x01 byte, so it gets no extra bit. */
    const uint32_t hibit = ctx->final ? 0 : (1u << 24);

    const uint32_t r0 = ctx->r[0], r1 = ctx->r[1], r2 = ctx->r[2],
                   r3 = ctx->r[3], r4 = ctx->r[4];
    /* 2^130 = 5 (mod p), so limbs that overflow are folded back times 5. */
    const uint32_t s1 = r1 * 5, s2 = r2 * 5, s3 = r3 * 5, s4 = r4 * 5;

    uint32_t h0 = ctx->h[0], h1 = ctx->h[1], h2 = ctx->h[2],
             h3 = ctx->h[3], h4 = ctx->h[4];

    while (bytes >= 16) {
        /* h += m */
        h0 += (load32_le(m + 0)) & MASK26;
        h1 += (load32_le(m + 3) >> 2) & MASK26;
        h2 += (load32_le(m + 6) >> 4) & MASK26;
        h3 += (load32_le(m + 9) >> 6) & MASK26;
        h4 += (load32_le(m + 12) >> 8) | hibit;

        /* h *= r (schoolbook multiplication with modular folding) */
        uint64_t d0 = (uint64_t)h0 * r0 + (uint64_t)h1 * s4 + (uint64_t)h2 * s3 +
                      (uint64_t)h3 * s2 + (uint64_t)h4 * s1;
        uint64_t d1 = (uint64_t)h0 * r1 + (uint64_t)h1 * r0 + (uint64_t)h2 * s4 +
                      (uint64_t)h3 * s3 + (uint64_t)h4 * s2;
        uint64_t d2 = (uint64_t)h0 * r2 + (uint64_t)h1 * r1 + (uint64_t)h2 * r0 +
                      (uint64_t)h3 * s4 + (uint64_t)h4 * s3;
        uint64_t d3 = (uint64_t)h0 * r3 + (uint64_t)h1 * r2 + (uint64_t)h2 * r1 +
                      (uint64_t)h3 * r0 + (uint64_t)h4 * s4;
        uint64_t d4 = (uint64_t)h0 * r4 + (uint64_t)h1 * r3 + (uint64_t)h2 * r2 +
                      (uint64_t)h3 * r1 + (uint64_t)h4 * r0;

        /* Partial reduction: carry 26-bit limbs. */
        uint32_t c;
        c = (uint32_t)(d0 >> 26); h0 = (uint32_t)d0 & MASK26;
        d1 += c; c = (uint32_t)(d1 >> 26); h1 = (uint32_t)d1 & MASK26;
        d2 += c; c = (uint32_t)(d2 >> 26); h2 = (uint32_t)d2 & MASK26;
        d3 += c; c = (uint32_t)(d3 >> 26); h3 = (uint32_t)d3 & MASK26;
        d4 += c; c = (uint32_t)(d4 >> 26); h4 = (uint32_t)d4 & MASK26;
        h0 += c * 5; c = h0 >> 26; h0 &= MASK26;
        h1 += c;

        m += 16;
        bytes -= 16;
    }

    ctx->h[0] = h0;
    ctx->h[1] = h1;
    ctx->h[2] = h2;
    ctx->h[3] = h3;
    ctx->h[4] = h4;
}

void poly1305_update(poly1305_ctx *ctx, const uint8_t *msg, size_t len)
{
    /* Fill a pending partial block first. */
    if (ctx->leftover) {
        size_t want = 16 - ctx->leftover;
        if (want > len) {
            want = len;
        }
        memcpy(ctx->buffer + ctx->leftover, msg, want);
        len -= want;
        msg += want;
        ctx->leftover += want;
        if (ctx->leftover < 16) {
            return;
        }
        poly1305_blocks(ctx, ctx->buffer, 16);
        ctx->leftover = 0;
    }

    /* Whole blocks straight from the input. */
    if (len >= 16) {
        size_t want = len & ~(size_t)15;
        poly1305_blocks(ctx, msg, want);
        msg += want;
        len -= want;
    }

    /* Keep the tail for later. */
    if (len) {
        memcpy(ctx->buffer, msg, len);
        ctx->leftover = len;
    }
}

void poly1305_finish(poly1305_ctx *ctx, uint8_t tag[POLY1305_TAG_SIZE])
{
    /* Last partial block: append 0x01 then zero padding. */
    if (ctx->leftover) {
        size_t i = ctx->leftover;
        ctx->buffer[i++] = 1;
        for (; i < 16; i++) {
            ctx->buffer[i] = 0;
        }
        ctx->final = 1;
        poly1305_blocks(ctx, ctx->buffer, 16);
    }

    uint32_t h0 = ctx->h[0], h1 = ctx->h[1], h2 = ctx->h[2],
             h3 = ctx->h[3], h4 = ctx->h[4];
    uint32_t c;

    /* Fully carry h. */
    c = h1 >> 26; h1 &= MASK26;
    h2 += c; c = h2 >> 26; h2 &= MASK26;
    h3 += c; c = h3 >> 26; h3 &= MASK26;
    h4 += c; c = h4 >> 26; h4 &= MASK26;
    h0 += c * 5; c = h0 >> 26; h0 &= MASK26;
    h1 += c;

    /* Compute g = h + 5 - 2^130 = h - p. */
    uint32_t g0 = h0 + 5; c = g0 >> 26; g0 &= MASK26;
    uint32_t g1 = h1 + c; c = g1 >> 26; g1 &= MASK26;
    uint32_t g2 = h2 + c; c = g2 >> 26; g2 &= MASK26;
    uint32_t g3 = h3 + c; c = g3 >> 26; g3 &= MASK26;
    uint32_t g4 = h4 + c - (1u << 26);

    /* Constant-time select: if g4 went negative, h < p and we keep h,
     * otherwise h >= p and we use g = h - p. */
    uint32_t mask = (g4 >> 31) - 1; /* all ones if h >= p */
    g0 &= mask; g1 &= mask; g2 &= mask; g3 &= mask; g4 &= mask;
    mask = ~mask;
    h0 = (h0 & mask) | g0;
    h1 = (h1 & mask) | g1;
    h2 = (h2 & mask) | g2;
    h3 = (h3 & mask) | g3;
    h4 = (h4 & mask) | g4;

    /* Repack 5 x 26-bit limbs into 4 x 32-bit words (h mod 2^128). */
    h0 = (h0) | (h1 << 26);
    h1 = (h1 >> 6) | (h2 << 20);
    h2 = (h2 >> 12) | (h3 << 14);
    h3 = (h3 >> 18) | (h4 << 8);

    /* tag = (h + s) mod 2^128 */
    uint64_t f;
    f = (uint64_t)h0 + ctx->pad[0];             h0 = (uint32_t)f;
    f = (uint64_t)h1 + ctx->pad[1] + (f >> 32); h1 = (uint32_t)f;
    f = (uint64_t)h2 + ctx->pad[2] + (f >> 32); h2 = (uint32_t)f;
    f = (uint64_t)h3 + ctx->pad[3] + (f >> 32); h3 = (uint32_t)f;

    store32_le(tag + 0, h0);
    store32_le(tag + 4, h1);
    store32_le(tag + 8, h2);
    store32_le(tag + 12, h3);

    /* Wipe the key-dependent state. */
    memset(ctx, 0, sizeof(*ctx));
}

void poly1305_mac(const uint8_t key[POLY1305_KEY_SIZE], const uint8_t *msg,
                  size_t len, uint8_t tag[POLY1305_TAG_SIZE])
{
    poly1305_ctx ctx;
    poly1305_init(&ctx, key);
    poly1305_update(&ctx, msg, len);
    poly1305_finish(&ctx, tag);
}
