/**
 * @file config.h
 * @brief All benchmark settings in one place.
 *
 * Change the values here, rebuild and flash. Every run prints its settings as
 * META rows so the results files always document how they were produced.
 */
#ifndef CONFIG_H
#define CONFIG_H

#include <stdint.h>

#include "ciphers.h"

/* ========================= General ========================= */
#define FIRMWARE_VERSION "1.0.0"
#define SERIAL_BAUD      115200
#define CPU_FREQ_MHZ     240      /* 80, 160 or 240 */
#define DEVICE_ID        "esp32"  /* used in MQTT topics: bench/<DEVICE_ID>/... */
#define STATUS_LED_PIN   2        /* on-board blue LED of ESP32 DevKit V1 */
#define RERUN_BUTTON_PIN 0        /* BOOT button: press after the run to restart it */

/* ===================== Which phases run ===================== */
/* Phase 1 needs only the board. Phase 2 needs Wi-Fi + broker.
 * Phase 3 needs Wi-Fi + broker + INA219/INA226 (skipped if no sensor found). */
#define RUN_CRYPTO_BENCH 1
#define RUN_MQTT_BENCH   0  /* in progress */
#define RUN_ENERGY_BENCH 0  /* in progress */

/* ============ Phase 1: crypto micro-benchmark (cycles) ============ */
#define CRYPTO_ITERATIONS 200  /* measured runs per (cipher, size, operation) */
#define CRYPTO_WARMUP     20   /* un-measured runs to fill the flash cache */
static const uint16_t CRYPTO_SIZES[] = {16, 32, 64, 128, 256, 512, 1024};

/* ================ Phase 2: MQTT round-trip latency ================ */
/* The ESP32 subscribes to its own topic, so the broker sends every message
 * straight back: RTT = encrypt + publish + broker + Wi-Fi + receive. */
#define MQTT_MESSAGES_PER_TEST 100
#define MQTT_WARMUP_MESSAGES   10
#define MQTT_TIMEOUT_MS        2000
#define MQTT_GAP_MS            20     /* pause between messages */
#define MQTT_BUFFER_SIZE       2048   /* PubSubClient buffer, must fit 1024 B + overhead + topic */
#define WIFI_POWER_SAVE        0      /* 0 = modem sleep off (lower, stable latency) */
static const uint16_t MQTT_SIZES[] = {16, 64, 256, 1024};
static const CipherId MQTT_CIPHERS[] = {
    CipherId::PLAIN,
    CipherId::CHACHA20_POLY1305,
    CipherId::AES128_GCM,
};

/* ============ Phase 3: energy (INA219 / INA226 current sensor) ============ */
#define I2C_SDA_PIN          21
#define I2C_SCL_PIN          22
#define POWER_SENSOR_ADDR    0x40   /* default address of both INA219 and INA226 modules */
#define SHUNT_OHMS           0.1f   /* shunt resistor on the module: "R100" = 0.1 ohm, "R010" = 0.01 ohm */
#define POWER_SAMPLE_PERIOD_MS 2    /* how often the sensor is read */
#define ENERGY_WINDOW_MS     10000  /* length of one measurement window */
#define ENERGY_REPEATS       3      /* each window is repeated, for error bars */
#define ENERGY_CPU_PAYLOAD   256    /* payload size for the CPU-only (no radio) loops */
#define ENERGY_MQTT_RATE_HZ  10     /* messages per second in the MQTT energy test */
static const uint16_t ENERGY_MQTT_SIZES[] = {64, 256};
static const CipherId ENERGY_CPU_CIPHERS[] = {
    CipherId::PLAIN,
    CipherId::CHACHA20,
    CipherId::CHACHA20_POLY1305,
    CipherId::AES128_GCM,
};
static const CipherId ENERGY_MQTT_CIPHERS[] = {
    CipherId::PLAIN,
    CipherId::CHACHA20_POLY1305,
    CipherId::AES128_GCM,
};

/* ===================== Result output ===================== */
/* Results always go to the serial port. During the energy test the board is
 * powered through the sensor (USB unplugged), so results are ALSO published to
 * bench/<DEVICE_ID>/results; record them with tools/mqtt_logger.py. */
#define FORWARD_RESULTS_OVER_MQTT  1
#define FORWARD_RAW_ROWS_OVER_MQTT 0  /* per-message MQTT_RAW rows (1200 lines) */

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

#endif  // CONFIG_H
