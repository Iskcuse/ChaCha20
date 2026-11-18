/**
 * @file ciphers.h
 * @brief One common interface for every payload protection mode we compare.
 *
 * Wire format produced by seal() (all little pieces concatenated):
 *
 *   plain              : payload
 *   chacha20           : nonce(12) | ciphertext
 *   chacha20-poly1305  : nonce(12) | ciphertext | tag(16)
 *   mbedtls-chachapoly : nonce(12) | ciphertext | tag(16)
 *   aes128-ctr         : nonce(12) | ciphertext            (counter block = nonce | 00000000)
 *   aes128-gcm         : nonce(12) | ciphertext | tag(16)
 *
 * For AEAD modes the MQTT topic is passed as associated data (AAD), so a
 * message copied to a different topic fails authentication.
 */
#ifndef CIPHERS_H
#define CIPHERS_H

#include <stddef.h>
#include <stdint.h>

enum class CipherId : uint8_t {
    PLAIN = 0,          ///< no encryption - the baseline
    CHACHA20,           ///< ChaCha20 stream cipher only (no integrity), own code
    CHACHA20_POLY1305,  ///< ChaCha20-Poly1305 AEAD, own code (RFC 8439)
    MBEDTLS_CHACHAPOLY, ///< ChaCha20-Poly1305 from mbedTLS (only if the core enables it)
    AES128_CTR,         ///< AES-128-CTR via mbedTLS -> ESP32 AES hardware accelerator
    AES128_GCM,         ///< AES-128-GCM AEAD via mbedTLS (HW AES + software GHASH)
    COUNT
};

struct CipherInfo {
    const char *name;  ///< short name, used in CSV output and MQTT topics
    const char *impl;  ///< where the implementation comes from
    bool aead;         ///< provides integrity/authentication
    bool hwAccel;      ///< uses the ESP32 crypto hardware
    size_t overhead;   ///< bytes added to every message on the wire
};

namespace ciphers {

/** Largest number of bytes any mode adds (nonce 12 + tag 16). */
constexpr size_t MAX_OVERHEAD = 28;

/** Load keys and initialise library contexts. Call once at boot. */
bool begin(const uint8_t chachaKey[32], const uint8_t aesKey[16]);

/** False if the mode was not compiled into this Arduino core (e.g. mbedTLS ChaChaPoly). */
bool available(CipherId id);

const CipherInfo &info(CipherId id);

/**
 * Protect a payload.
 * @param out buffer of at least len + MAX_OVERHEAD bytes
 * @return number of bytes written to out (the MQTT payload length)
 */
size_t seal(CipherId id, const uint8_t *aad, size_t aadLen,
            const uint8_t *in, size_t len, uint8_t *out);

/**
 * Verify (AEAD) and decrypt a payload produced by seal().
 * @return plaintext length, or -1 if the message is malformed or was tampered with
 */
int open(CipherId id, const uint8_t *aad, size_t aadLen,
         const uint8_t *in, size_t inLen, uint8_t *out);

/**
 * Known-answer test (RFC 8439 section 2.8.2) + round-trip and tamper test of
 * every available mode. Prints SELFTEST rows. Returns true if all passed.
 */
bool selfTest();

}  // namespace ciphers

#endif  // CIPHERS_H
