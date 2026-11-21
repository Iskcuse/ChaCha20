/**
 * @file mqtt_bench.cpp
 * @brief Phase 2 - MQTT round-trip latency, plain vs. encrypted.
 *
 * The ESP32 subscribes to bench/<id>/echo/# and publishes to
 * bench/<id>/echo/<cipher>. Mosquitto delivers each message back to the
 * sender, so one device measures the complete round trip:
 *
 *   t0 -> seal() -> publish -> Wi-Fi -> broker -> Wi-Fi -> callback (t1) -> open()
 *
 *   rtt_us = t1 - t0         (includes encryption, not decryption)
 *   e2e    = rtt_us + dec_us (computed in analysis)
 *
 * Output rows (per message, then one summary per test):
 *   MQTT_RAW,<cipher>,<size>,<wire_len>,<seq>,<rtt_us>,<enc_us>,<dec_us>,<ok>
 *   MQTT,<cipher>,<size>,<wire_len>,<sent>,<received>,<lost>,<rtt_min>,<rtt_median>,
 *        <rtt_mean>,<rtt_p95>,<rtt_max>,<enc_median_us>,<dec_median_us>
 */
#include <Arduino.h>
#include <esp_timer.h>

#include "benchmarks.h"
#include "ciphers.h"
#include "config.h"
#include "net.h"
#include "report.h"
#include "stats.h"

namespace {

constexpr size_t MAX_SIZE = 1024;
constexpr size_t N = MQTT_MESSAGES_PER_TEST;

uint8_t s_plain[MAX_SIZE];
uint8_t s_wire[MAX_SIZE + ciphers::MAX_OVERHEAD];
uint8_t s_back[MAX_SIZE + ciphers::MAX_OVERHEAD];

/* Filled by the MQTT callback. */
uint8_t s_rx[MAX_SIZE + ciphers::MAX_OVERHEAD];
size_t s_rxLen = 0;
int64_t s_rxTime = 0;
bool s_rxReady = false;
char s_expectTopic[96];

/* Per-message results of the current test. */
struct Sample {
    uint32_t rttUs;
    uint32_t encCycles;
    uint32_t decCycles;
    bool ok;
};
Sample s_samples[N];
uint32_t s_tmp[N];

void onMessage(char *topic, uint8_t *payload, unsigned int length)
{
    const int64_t now = esp_timer_get_time();  // timestamp first, before any work
    if (s_rxReady || strcmp(topic, s_expectTopic) != 0 || length > sizeof(s_rx)) {
        return;
    }
    memcpy(s_rx, payload, length);
    s_rxLen = length;
    s_rxTime = now;
    s_rxReady = true;
}

/* Sends one message and waits for its echo. Returns false on timeout. */
bool roundTrip(CipherId id, size_t size, uint32_t seq, Sample &out)
{
    PubSubClient &mqtt = net::mqtt();
    const uint8_t *aad = (const uint8_t *)s_expectTopic;
    const size_t aadLen = strlen(s_expectTopic);

    /* Plaintext: 4-byte sequence number, then a simple pattern. */
    memcpy(s_plain, &seq, 4);
    for (size_t i = 4; i < size; i++) {
        s_plain[i] = (uint8_t)(seq + i);
    }

    s_rxReady = false;
    const int64_t t0 = esp_timer_get_time();
    const uint32_t c0 = cpuCycles();
    const size_t wireLen = ciphers::seal(id, aad, aadLen, s_plain, size, s_wire);
    const uint32_t c1 = cpuCycles();
    mqtt.publish(s_expectTopic, s_wire, wireLen, false);

    const int64_t deadline = t0 + (int64_t)MQTT_TIMEOUT_MS * 1000;
    while (esp_timer_get_time() < deadline) {
        mqtt.loop();
        if (!s_rxReady) {
            yield();
            continue;
        }
        /* Got something on our topic: verify + decrypt and check the sequence
         * number (a late echo of an older, timed-out message is skipped). */
        const uint32_t c2 = cpuCycles();
        const int n = ciphers::open(id, aad, aadLen, s_rx, s_rxLen, s_back);
        const uint32_t c3 = cpuCycles();
        uint32_t rxSeq = 0;
        if (n >= 4) {
            memcpy(&rxSeq, s_back, 4);
        }
        if (n >= 4 && rxSeq != seq) {
            s_rxReady = false;  // not ours, keep waiting
            continue;
        }
        out.rttUs = (uint32_t)(s_rxTime - t0);
        out.encCycles = c1 - c0;
        out.decCycles = c3 - c2;
        out.ok = (n == (int)size) && memcmp(s_back, s_plain, size) == 0;
        return true;
    }
    out = Sample{0, c1 - c0, 0, false};
    return false;
}

void runTest(CipherId id, size_t size, uint32_t mhz, uint32_t &seq)
{
    const CipherInfo &ci = ciphers::info(id);
    char suffix[48];
    snprintf(suffix, sizeof(suffix), "echo/%s", ci.name);
    net::topic(s_expectTopic, sizeof(s_expectTopic), suffix);
    const size_t wireLen = size + ci.overhead;

    Sample warm;
    for (int i = 0; i < MQTT_WARMUP_MESSAGES; i++) {
        roundTrip(id, size, seq++, warm);
        delay(MQTT_GAP_MS);
    }

    size_t received = 0;
    for (size_t i = 0; i < N; i++) {
        if (roundTrip(id, size, seq++, s_samples[i])) {
            received++;
        }
        /* Small pause, still servicing the client so late echoes are drained. */
        const uint32_t until = millis() + MQTT_GAP_MS;
        while ((int32_t)(millis() - until) < 0) {
            net::mqtt().loop();
            delay(1);
        }
    }

    /* Raw rows are printed after the timed loop so printing does not disturb it. */
    for (size_t i = 0; i < N; i++) {
        report::raw("MQTT_RAW,%s,%u,%u,%u,%lu,%.2f,%.2f,%d", ci.name, (unsigned)size,
                    (unsigned)wireLen, (unsigned)i, (unsigned long)s_samples[i].rttUs,
                    (double)s_samples[i].encCycles / mhz, (double)s_samples[i].decCycles / mhz,
                    s_samples[i].ok ? 1 : 0);
    }

    /* Summary over the successful round trips only. */
    size_t k = 0;
    for (size_t i = 0; i < N; i++) {
        if (s_samples[i].ok) s_tmp[k++] = s_samples[i].rttUs;
    }
    Stats rtt = computeStats(s_tmp, k);
    k = 0;
    for (size_t i = 0; i < N; i++) {
        if (s_samples[i].ok) s_tmp[k++] = s_samples[i].encCycles;
    }
    Stats enc = computeStats(s_tmp, k);
    k = 0;
    for (size_t i = 0; i < N; i++) {
        if (s_samples[i].ok) s_tmp[k++] = s_samples[i].decCycles;
    }
    Stats dec = computeStats(s_tmp, k);

    report::line("MQTT,%s,%u,%u,%u,%u,%u,%lu,%lu,%.1f,%lu,%lu,%.2f,%.2f", ci.name,
                 (unsigned)size, (unsigned)wireLen, (unsigned)N, (unsigned)k,
                 (unsigned)(N - received), (unsigned long)rtt.min, (unsigned long)rtt.median,
                 rtt.mean, (unsigned long)rtt.p95, (unsigned long)rtt.max,
                 (double)enc.median / mhz, (double)dec.median / mhz);
}

}  // namespace

namespace mqtt_bench {

void run()
{
    PubSubClient &mqtt = net::mqtt();
    const uint32_t mhz = getCpuFrequencyMhz();
    char sub[96];
    net::topic(sub, sizeof(sub), "echo/#");

    mqtt.setCallback(onMessage);
    if (!mqtt.subscribe(sub, 0)) {
        report::line("ERROR,mqtt,subscribe_failed");
        return;
    }
    /* Give the broker a moment to register the subscription. */
    for (int i = 0; i < 50; i++) {
        mqtt.loop();
        delay(10);
    }

    report::line("PHASE,mqtt,start");
    report::line("#COLUMNS,MQTT_RAW,cipher,size,wire_len,seq,rtt_us,enc_us,dec_us,ok");
    report::line("#COLUMNS,MQTT,cipher,size,wire_len,sent,received,lost,rtt_min_us,"
                 "rtt_median_us,rtt_mean_us,rtt_p95_us,rtt_max_us,enc_median_us,dec_median_us");

    uint32_t seq = 0;
    digitalWrite(STATUS_LED_PIN, HIGH);
    for (size_t c = 0; c < ARRAY_LEN(MQTT_CIPHERS); c++) {
        const CipherId id = MQTT_CIPHERS[c];
        if (!ciphers::available(id)) {
            report::line("MQTT_SKIP,%s,unavailable", ciphers::info(id).name);
            continue;
        }
        for (size_t s = 0; s < ARRAY_LEN(MQTT_SIZES); s++) {
            runTest(id, MQTT_SIZES[s], mhz, seq);
        }
    }
    digitalWrite(STATUS_LED_PIN, LOW);

    mqtt.unsubscribe(sub);
    mqtt.setCallback(nullptr);
    report::line("PHASE,mqtt,end");
}

}  // namespace mqtt_bench
