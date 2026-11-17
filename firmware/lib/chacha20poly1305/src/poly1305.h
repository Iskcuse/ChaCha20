/**
 * @file poly1305.h
 * @brief Poly1305 one-time authenticator (RFC 8439 section 2.5).
 *
 * 32-bit implementation using 26-bit limbs (the "poly1305-donna-32" approach),
 * a good fit for the 32-bit Xtensa / RISC-V cores of the ESP32 family.
 */
#ifndef POLY1305_H
#define POLY1305_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define POLY1305_KEY_SIZE 32
#define POLY1305_TAG_SIZE 16

/** Streaming state. Treat as opaque. */
typedef struct {
    uint32_t r[5];      /**< clamped key part r, 26-bit limbs */
    uint32_t h[5];      /**< accumulator, 26-bit limbs        */
    uint32_t pad[4];    /**< key part s                       */
    size_t leftover;    /**< bytes waiting in buffer          */
    uint8_t buffer[16]; /**< partial block                    */
    uint8_t final;      /**< set while processing last block  */
} poly1305_ctx;

/** Start a new MAC with a 32-byte one-time key. */
void poly1305_init(poly1305_ctx *ctx, const uint8_t key[POLY1305_KEY_SIZE]);

/** Absorb `len` bytes of message. Can be called many times. */
void poly1305_update(poly1305_ctx *ctx, const uint8_t *msg, size_t len);

/** Produce the 16-byte tag and wipe the state. */
void poly1305_finish(poly1305_ctx *ctx, uint8_t tag[POLY1305_TAG_SIZE]);

/** One-shot helper. */
void poly1305_mac(const uint8_t key[POLY1305_KEY_SIZE], const uint8_t *msg,
                  size_t len, uint8_t tag[POLY1305_TAG_SIZE]);

#ifdef __cplusplus
}
#endif

#endif /* POLY1305_H */
