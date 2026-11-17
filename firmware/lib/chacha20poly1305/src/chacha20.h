/**
 * @file chacha20.h
 * @brief ChaCha20 stream cipher (RFC 8439), portable C implementation.
 *
 * The ESP32 has hardware accelerators for AES and SHA, but NOT for ChaCha20,
 * so ChaCha20 always runs in software on the CPU. This file is a small,
 * dependency-free implementation so the benchmark does not depend on whether
 * the Arduino core was built with MBEDTLS_CHACHA20_C enabled.
 *
 * Correctness is checked against RFC 8439 test vectors in
 * firmware/test/test_rfc8439 (run with `pio test -e native`).
 */
#ifndef CHACHA20_H
#define CHACHA20_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CHACHA20_KEY_SIZE   32  /**< 256-bit key            */
#define CHACHA20_NONCE_SIZE 12  /**< 96-bit nonce (RFC 8439) */
#define CHACHA20_BLOCK_SIZE 64  /**< keystream block size    */

/**
 * Produce one 64-byte keystream block (RFC 8439 section 2.3).
 *
 * @param key      32-byte key
 * @param counter  32-bit block counter
 * @param nonce    12-byte nonce
 * @param out      64-byte output block
 */
void chacha20_block(const uint8_t key[CHACHA20_KEY_SIZE], uint32_t counter,
                    const uint8_t nonce[CHACHA20_NONCE_SIZE],
                    uint8_t out[CHACHA20_BLOCK_SIZE]);

/**
 * Encrypt or decrypt `len` bytes (XOR with the keystream, RFC 8439 section 2.4).
 * Encryption and decryption are the same operation. `in` and `out` may point
 * to the same buffer (in-place operation).
 *
 * @param key      32-byte key
 * @param counter  initial block counter (RFC 8439 AEAD uses 1)
 * @param nonce    12-byte nonce, must never repeat for the same key
 * @param in       input bytes
 * @param out      output bytes
 * @param len      number of bytes
 */
void chacha20_xor(const uint8_t key[CHACHA20_KEY_SIZE], uint32_t counter,
                  const uint8_t nonce[CHACHA20_NONCE_SIZE],
                  const uint8_t *in, uint8_t *out, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* CHACHA20_H */
