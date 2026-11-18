/**
 * @file secrets.example.h
 * @brief Template for your private settings.
 *
 *   1. Copy this file to   include/secrets.h
 *   2. Fill in your Wi-Fi and broker settings
 *   3. Generate your own keys:  python tools/make_keys.py
 *
 * include/secrets.h is listed in .gitignore and is never committed.
 */
#ifndef SECRETS_H
#define SECRETS_H

#include <stdint.h>

/* ---- Wi-Fi (2.4 GHz only, the ESP32 does not support 5 GHz) ---- */
#define WIFI_SSID     "your-wifi-name"
#define WIFI_PASSWORD "your-wifi-password"

/* ---- MQTT broker (Mosquitto on your laptop) ---- */
#define MQTT_BROKER_HOST "192.168.1.100"  /* laptop IP, see docs/setup.md */
#define MQTT_BROKER_PORT 1883
#define MQTT_USERNAME    ""               /* empty = anonymous */
#define MQTT_PASSWORD    ""

/* ---- Pre-shared keys (DEMO VALUES - replace them!) ---- */
/* 256-bit key for ChaCha20 / ChaCha20-Poly1305 */
static const uint8_t CHACHA_KEY[32] = {
    0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
    0x88, 0x89, 0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f,
    0x90, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97,
    0x98, 0x99, 0x9a, 0x9b, 0x9c, 0x9d, 0x9e, 0x9f};

/* 128-bit key for AES-128-CTR / AES-128-GCM */
static const uint8_t AES_KEY[16] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f};

#endif /* SECRETS_H */
