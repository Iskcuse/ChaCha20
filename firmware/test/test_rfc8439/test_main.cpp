/**
 * Unit tests for the ChaCha20-Poly1305 library.
 *
 * Run on the PC (no board needed):   pio test -e native
 * Run on the ESP32 itself:           pio test -e esp32dev
 *
 * Vectors: RFC 8439 sections 2.3.2, 2.4.2, 2.5.2, 2.8.2 plus random vectors
 * generated with pyca/cryptography (tools/gen_test_vectors.py).
 */
#include <string.h>
#include <unity.h>

#include "chacha20poly1305.h"
#include "test_vectors.h"

void setUp(void) {}
void tearDown(void) {}

static void test_chacha20_block(void)
{
    uint8_t out[64];
    chacha20_block(TV_BLOCK_KEY, 1, TV_BLOCK_NONCE, out);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(TV_BLOCK_OUT, out, 64);
}

static void test_chacha20_encrypt(void)
{
    uint8_t out[TV_ENC_LEN];
    chacha20_xor(TV_BLOCK_KEY, 1, TV_ENC_NONCE, TV_ENC_PT, out, TV_ENC_LEN);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(TV_ENC_CT, out, TV_ENC_LEN);
}

static void test_chacha20_in_place(void)
{
    uint8_t buf[TV_ENC_LEN];
    memcpy(buf, TV_ENC_PT, TV_ENC_LEN);
    chacha20_xor(TV_BLOCK_KEY, 1, TV_ENC_NONCE, buf, buf, TV_ENC_LEN);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(TV_ENC_CT, buf, TV_ENC_LEN);
}

static void test_poly1305(void)
{
    uint8_t tag[16];
    poly1305_mac(TV_POLY_KEY, TV_POLY_MSG, TV_POLY_LEN, tag);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(TV_POLY_TAG, tag, 16);
}

static void test_poly1305_streaming(void)
{
    /* Feeding the message in odd-sized pieces must give the same tag. */
    poly1305_ctx ctx;
    uint8_t tag[16];
    poly1305_init(&ctx, TV_POLY_KEY);
    poly1305_update(&ctx, TV_POLY_MSG, 3);
    poly1305_update(&ctx, TV_POLY_MSG + 3, 17);
    poly1305_update(&ctx, TV_POLY_MSG + 20, TV_POLY_LEN - 20);
    poly1305_finish(&ctx, tag);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(TV_POLY_TAG, tag, 16);
}

static void test_aead_encrypt(void)
{
    uint8_t ct[TV_ENC_LEN];
    uint8_t tag[16];
    chacha20poly1305_encrypt(TV_AEAD_KEY, TV_AEAD_NONCE, TV_AEAD_AAD,
                             TV_AEAD_AAD_LEN, TV_ENC_PT, TV_ENC_LEN, ct, tag);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(TV_AEAD_CT, ct, TV_ENC_LEN);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(TV_AEAD_TAG, tag, 16);
}

static void test_aead_decrypt(void)
{
    uint8_t pt[TV_ENC_LEN];
    int rc = chacha20poly1305_decrypt(TV_AEAD_KEY, TV_AEAD_NONCE, TV_AEAD_AAD,
                                      TV_AEAD_AAD_LEN, TV_AEAD_CT, TV_ENC_LEN,
                                      TV_AEAD_TAG, pt);
    TEST_ASSERT_EQUAL_INT(0, rc);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(TV_ENC_PT, pt, TV_ENC_LEN);
}

static void test_aead_rejects_tampering(void)
{
    uint8_t ct[TV_ENC_LEN];
    uint8_t pt[TV_ENC_LEN];
    uint8_t tag[16];

    /* 1) flipped ciphertext bit */
    memcpy(ct, TV_AEAD_CT, TV_ENC_LEN);
    ct[10] ^= 0x01;
    TEST_ASSERT_EQUAL_INT(-1, chacha20poly1305_decrypt(TV_AEAD_KEY, TV_AEAD_NONCE,
        TV_AEAD_AAD, TV_AEAD_AAD_LEN, ct, TV_ENC_LEN, TV_AEAD_TAG, pt));

    /* 2) flipped tag bit */
    memcpy(tag, TV_AEAD_TAG, 16);
    tag[0] ^= 0x80;
    TEST_ASSERT_EQUAL_INT(-1, chacha20poly1305_decrypt(TV_AEAD_KEY, TV_AEAD_NONCE,
        TV_AEAD_AAD, TV_AEAD_AAD_LEN, TV_AEAD_CT, TV_ENC_LEN, tag, pt));

    /* 3) wrong associated data (e.g. message replayed on another topic) */
    uint8_t aad[TV_AEAD_AAD_LEN];
    memcpy(aad, TV_AEAD_AAD, TV_AEAD_AAD_LEN);
    aad[0] ^= 0xff;
    TEST_ASSERT_EQUAL_INT(-1, chacha20poly1305_decrypt(TV_AEAD_KEY, TV_AEAD_NONCE,
        aad, TV_AEAD_AAD_LEN, TV_AEAD_CT, TV_ENC_LEN, TV_AEAD_TAG, pt));
}

static void test_aead_random_lengths(void)
{
    static uint8_t buf[1024];
    uint8_t tag[16];
    for (int i = 0; i < TV_RAND_COUNT; i++) {
        const size_t n = TV_RAND_LEN[i];
        chacha20poly1305_encrypt(TV_RAND_KEY, TV_RAND_NONCE[i], TV_RAND_AAD,
                                 TV_RAND_AAD_LEN, TV_RAND_PT[i], n, buf, tag);
        if (n) {
            TEST_ASSERT_EQUAL_HEX8_ARRAY(TV_RAND_SEALED[i], buf, n);
        }
        TEST_ASSERT_EQUAL_HEX8_ARRAY(TV_RAND_SEALED[i] + n, tag, 16);
    }
}

static void run_all(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_chacha20_block);
    RUN_TEST(test_chacha20_encrypt);
    RUN_TEST(test_chacha20_in_place);
    RUN_TEST(test_poly1305);
    RUN_TEST(test_poly1305_streaming);
    RUN_TEST(test_aead_encrypt);
    RUN_TEST(test_aead_decrypt);
    RUN_TEST(test_aead_rejects_tampering);
    RUN_TEST(test_aead_random_lengths);
    UNITY_END();
}

#ifdef ARDUINO
#include <Arduino.h>
void setup()
{
    delay(2000); /* give the serial monitor time to connect */
    run_all();
}
void loop() {}
#else
int main(void)
{
    run_all();
    return 0;
}
#endif
