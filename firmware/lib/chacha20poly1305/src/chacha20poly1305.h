/**
 * @file chacha20poly1305.h
 * @brief ChaCha20-Poly1305 AEAD (RFC 8439 section 2.8).
 *
 * AEAD = Authenticated Encryption with Associated Data:
 *   - ChaCha20 hides the payload (confidentiality)
 *   - Poly1305 produces a 16-byte tag, so any modification of the ciphertext
 *     or of the associated data (here: the MQTT topic) is detected.
 *
 * Wire format used by this project for one MQTT message:
 *
 *   +-----------+--------------------+---------+
 *   | nonce 12B | ciphertext (N B)   | tag 16B |
 *   +-----------+--------------------+---------+
 *
 * i.e. every encrypted message is exactly 28 bytes larger than the plaintext.
 */
#ifndef CHACHA20POLY1305_H
#define CHACHA20POLY1305_H

#include <stddef.h>
#include <stdint.h>

#include "chacha20.h"
#include "poly1305.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CHACHA20POLY1305_KEY_SIZE   32
#define CHACHA20POLY1305_NONCE_SIZE 12
#define CHACHA20POLY1305_TAG_SIZE   16
/** Extra bytes added to each message by the wire format above. */
#define CHACHA20POLY1305_OVERHEAD (CHACHA20POLY1305_NONCE_SIZE + CHACHA20POLY1305_TAG_SIZE)

/**
 * Encrypt and authenticate.
 *
 * @param key     32-byte key
 * @param nonce   12-byte nonce (must be unique per key!)
 * @param aad     associated data (authenticated, not encrypted), may be NULL if aad_len == 0
 * @param aad_len length of aad
 * @param pt      plaintext
 * @param len     plaintext length
 * @param ct      ciphertext output, `len` bytes (may equal pt)
 * @param tag     16-byte tag output
 */
void chacha20poly1305_encrypt(const uint8_t key[CHACHA20POLY1305_KEY_SIZE],
                              const uint8_t nonce[CHACHA20POLY1305_NONCE_SIZE],
                              const uint8_t *aad, size_t aad_len,
                              const uint8_t *pt, size_t len,
                              uint8_t *ct, uint8_t tag[CHACHA20POLY1305_TAG_SIZE]);

/**
 * Verify and decrypt. The tag is checked BEFORE anything is decrypted.
 *
 * @return 0 on success, -1 if the tag does not match (output is zeroed).
 */
int chacha20poly1305_decrypt(const uint8_t key[CHACHA20POLY1305_KEY_SIZE],
                             const uint8_t nonce[CHACHA20POLY1305_NONCE_SIZE],
                             const uint8_t *aad, size_t aad_len,
                             const uint8_t *ct, size_t len,
                             const uint8_t tag[CHACHA20POLY1305_TAG_SIZE],
                             uint8_t *pt);

#ifdef __cplusplus
}
#endif

#endif /* CHACHA20POLY1305_H */
