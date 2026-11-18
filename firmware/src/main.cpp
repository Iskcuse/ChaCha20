/**
 * @file main.cpp
 * @brief ESP32 ChaCha20 Micro-Cryptography Benchmark - entry point.
 *
 * Research question:
 *   What is the latency and energy overhead of ChaCha20(-Poly1305) payload
 *   encryption compared with unencrypted MQTT payloads on an ESP32?
 *
 * The firmware runs three phases once after boot and prints CSV rows:
 *   1. crypto  - CPU clock cycles per encrypt/decrypt (no Wi-Fi running)
 *   2. mqtt    - MQTT round-trip latency through a Mosquitto broker
 *   3. energy  - current/energy with an INA219/INA226 (if one is connected)
 *
 * Press the BOOT button afterwards to run everything again.
 * Record the output with tools/serial_logger.py (or tools/mqtt_logger.py when
 * the board runs from the external supply during the energy phase).
 */
#include <Arduino.h>

#include "benchmarks.h"
#include "ciphers.h"
#include "config.h"
#include "report.h"

/* The network part is compiled only when a phase needs it, so the crypto
 * benchmark also builds on its own (RUN_MQTT_BENCH 0 and RUN_ENERGY_BENCH 0). */
#define NEED_NETWORK (RUN_MQTT_BENCH || RUN_ENERGY_BENCH)
#if NEED_NETWORK
#include "net.h"
#endif

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Missing include/secrets.h - copy include/secrets.example.h to include/secrets.h and edit it."
#endif

#if NEED_NETWORK
static char s_resultsTopic[64];
#endif

static void printMeta()
{
    report::line("#COLUMNS,META,key,value");
    report::line("META,firmware_version,%s", FIRMWARE_VERSION);
    report::line("META,chip_model,%s", ESP.getChipModel());
    report::line("META,chip_revision,%d", (int)ESP.getChipRevision());
    report::line("META,chip_cores,%d", (int)ESP.getChipCores());
    report::line("META,cpu_mhz,%lu", (unsigned long)getCpuFrequencyMhz());
    report::line("META,sdk_version,%s", ESP.getSdkVersion());
    report::line("META,free_heap,%lu", (unsigned long)ESP.getFreeHeap());
    for (size_t c = 0; c < (size_t)CipherId::COUNT; c++) {
        const CipherInfo &ci = ciphers::info((CipherId)c);
        report::line("CIPHER,%s,%s,aead=%d,hw=%d,overhead=%u,available=%d", ci.name, ci.impl,
                     ci.aead, ci.hwAccel, (unsigned)ci.overhead,
                     ciphers::available((CipherId)c));
    }
}

void setup()
{
    Serial.begin(SERIAL_BAUD);
    pinMode(STATUS_LED_PIN, OUTPUT);
    pinMode(RERUN_BUTTON_PIN, INPUT_PULLUP);
    digitalWrite(STATUS_LED_PIN, LOW);
    delay(2000);  // time to open the serial monitor

    setCpuFrequencyMhz(CPU_FREQ_MHZ);

    report::line("BEGIN,esp32-chacha20-benchmark");
    if (!ciphers::begin(CHACHA_KEY, AES_KEY)) {
        report::line("ERROR,cipher_init_failed");
        return;
    }
    printMeta();

    if (!ciphers::selfTest()) {
        report::line("ERROR,selftest_failed,benchmark_stopped");
        return;
    }

    /* Phase 1 runs before Wi-Fi is started: no radio interrupts. */
#if RUN_CRYPTO_BENCH
    crypto_bench::run();
#endif

#if NEED_NETWORK
    {
        if (!net::connect()) {
            report::line("ERROR,network_unavailable,skipping_mqtt_and_energy");
            report::line("DONE");
            return;
        }
        /* From now on results are also published to bench/<id>/results. */
        net::topic(s_resultsTopic, sizeof(s_resultsTopic), "results");
        report::attachMqtt(&net::mqtt(), s_resultsTopic);
        report::line("META,results_topic,%s", s_resultsTopic);

#if RUN_MQTT_BENCH
        mqtt_bench::run();
#endif
#if RUN_ENERGY_BENCH
        energy_bench::run();
#endif
    }
#endif

    report::line("DONE");
}

void loop()
{
#if NEED_NETWORK
    net::loop();
#endif

    /* Blink slowly = finished. Press BOOT to run the benchmark again. */
    static uint32_t lastBlink = 0;
    if (millis() - lastBlink > 1000) {
        lastBlink = millis();
        digitalWrite(STATUS_LED_PIN, !digitalRead(STATUS_LED_PIN));
    }
    if (digitalRead(RERUN_BUTTON_PIN) == LOW) {
        delay(50);
        if (digitalRead(RERUN_BUTTON_PIN) == LOW) {
            report::line("RESTART,button");
            delay(100);
            ESP.restart();
        }
    }
}
