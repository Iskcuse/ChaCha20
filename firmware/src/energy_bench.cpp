/**
 * @file energy_bench.cpp
 * @brief Phase 3 - energy cost of encryption.
 *
 * Three kinds of measurement window (each ENERGY_WINDOW_MS long, repeated
 * ENERGY_REPEATS times):
 *
 *   idle  - Wi-Fi + MQTT connected, CPU idle. Gives the baseline power P_idle.
 *   cpu   - the CPU seals ENERGY_CPU_PAYLOAD-byte messages in a tight loop
 *           (no radio traffic). Energy per operation above idle:
 *               (E_window - P_idle * T) / ops
 *   mqtt  - a realistic sensor node: seal + publish ENERGY_MQTT_RATE_HZ
 *           messages per second. Energy per message above idle, same formula.
 *
 * Output row:
 *   ENERGY,<test>,<cipher>,<size>,<rep>,<duration_ms>,<ops>,<samples>,<avg_mA>,
 *          <min_mA>,<max_mA>,<avg_V>,<avg_mW>,<energy_mJ>,<uJ_per_op_total>,
 *          <uJ_per_op_above_idle>
 *
 * IMPORTANT: during this phase the board must be powered THROUGH the sensor
 * (see docs/setup.md). If USB also powers it, the sensor only sees part of
 * the current and the numbers are wrong.
 */
#include <Arduino.h>
#include <esp_timer.h>

#include "benchmarks.h"
#include "ciphers.h"
#include "config.h"
#include "net.h"
#include "power_monitor.h"
#include "report.h"

namespace {

constexpr size_t MAX_SIZE = 1024;
uint8_t s_plain[MAX_SIZE];
uint8_t s_wire[MAX_SIZE + ciphers::MAX_OVERHEAD];
double s_idlePower_mW = 0;

void emit(const char *test, const char *cipher, size_t size, int rep, uint32_t ops,
          const power::Window &w)
{
    const double T = w.durationMs / 1000.0;
    const double perOpTotal = ops ? w.energy_mJ * 1000.0 / ops : 0;  // uJ
    const double aboveIdle_mJ = w.energy_mJ - s_idlePower_mW * T;
    const double perOpAbove = ops ? aboveIdle_mJ * 1000.0 / ops : 0;  // uJ
    report::line("ENERGY,%s,%s,%u,%d,%lu,%lu,%lu,%.3f,%.2f,%.2f,%.4f,%.2f,%.2f,%.4f,%.4f",
                 test, cipher, (unsigned)size, rep, (unsigned long)w.durationMs,
                 (unsigned long)ops, (unsigned long)w.samples, w.avgCurrent_mA,
                 w.minCurrent_mA, w.maxCurrent_mA, w.avgVoltage_V, w.avgPower_mW,
                 w.energy_mJ, perOpTotal, perOpAbove);
}

/* Keep MQTT alive while waiting, letting the CPU idle in between. */
void idleFor(uint32_t ms)
{
    const uint32_t start = millis();
    while (millis() - start < ms) {
        net::loop();
        delay(1);
    }
}

void idleWindow(int rep)
{
    power::windowBegin();
    idleFor(ENERGY_WINDOW_MS);
    power::Window w = power::windowEnd();
    emit("idle", "none", 0, rep, 0, w);
}

void cpuWindow(CipherId id, int rep)
{
    const char aad[] = "bench/" DEVICE_ID "/energy";
    uint32_t ops = 0;
    const int64_t end = esp_timer_get_time() + (int64_t)ENERGY_WINDOW_MS * 1000;

    power::windowBegin();
    while (esp_timer_get_time() < end) {
        ciphers::seal(id, (const uint8_t *)aad, sizeof(aad) - 1, s_plain,
                      ENERGY_CPU_PAYLOAD, s_wire);
        ops++;
        if ((ops & 0x3ff) == 0) {
            yield();
        }
    }
    power::Window w = power::windowEnd();
    emit("cpu", ciphers::info(id).name, ENERGY_CPU_PAYLOAD, rep, ops, w);
    idleFor(500);  // let the MQTT connection catch up
}

void mqttWindow(CipherId id, size_t size, int rep)
{
    char topic[96];
    char suffix[48];
    snprintf(suffix, sizeof(suffix), "data/%s", ciphers::info(id).name);
    net::topic(topic, sizeof(topic), suffix);
    const size_t topicLen = strlen(topic);

    const uint32_t periodMs = 1000 / ENERGY_MQTT_RATE_HZ;
    const uint32_t count = ENERGY_WINDOW_MS / periodMs;
    uint32_t ops = 0;

    power::windowBegin();
    const uint32_t start = millis();
    for (uint32_t k = 0; k < count; k++) {
        /* wait for this message's time slot (CPU idles meanwhile) */
        while ((int32_t)(millis() - (start + k * periodMs)) < 0) {
            net::mqtt().loop();
            delay(1);
        }
        memcpy(s_plain, &k, 4);
        const size_t n = ciphers::seal(id, (const uint8_t *)topic, topicLen, s_plain, size, s_wire);
        if (net::mqtt().publish(topic, s_wire, n, false)) {
            ops++;
        }
    }
    /* finish the last period so every window has the same length */
    while (millis() - start < ENERGY_WINDOW_MS) {
        net::mqtt().loop();
        delay(1);
    }
    power::Window w = power::windowEnd();
    emit("mqtt", ciphers::info(id).name, size, rep, ops, w);
}

}  // namespace

namespace energy_bench {

bool run()
{
    if (!power::begin()) {
        report::line("ENERGY_SKIP,no_current_sensor_found_at_0x%02x", POWER_SENSOR_ADDR);
        return false;
    }
    /* Quick sanity reading through the sampling task (only that task touches
     * the I2C bus from now on, so two tasks never interleave transactions). */
    power::windowBegin();
    delay(200);
    power::Window first = power::windowEnd();
    report::line("META,power_sensor,%s", power::sensorName());
    report::line("META,shunt_ohms,%.4f", (double)SHUNT_OHMS);
    report::line("META,first_reading,%.3fV,%.2fmA,%lu_samples", first.avgVoltage_V,
                 first.avgCurrent_mA, (unsigned long)first.samples);
    if (first.samples == 0) {
        report::line("ENERGY_SKIP,sensor_not_responding");
        return false;
    }

    for (size_t k = 0; k < sizeof(s_plain); k++) {
        s_plain[k] = (uint8_t)k;
    }

    digitalWrite(STATUS_LED_PIN, LOW);  // LED off: its current would bias the numbers
    report::line("PHASE,energy,start");
    report::line("#COLUMNS,ENERGY,test,cipher,size,rep,duration_ms,ops,samples,avg_mA,"
                 "min_mA,max_mA,avg_V,avg_mW,energy_mJ,uJ_per_op_total,uJ_per_op_above_idle");
    idleFor(2000);  // settle

    /* 1) Baseline */
    double sum = 0;
    for (int r = 0; r < ENERGY_REPEATS; r++) {
        power::windowBegin();
        idleFor(ENERGY_WINDOW_MS);
        power::Window w = power::windowEnd();
        sum += w.avgPower_mW;
        emit("idle", "none", 0, r, 0, w);  // s_idlePower_mW still 0 here
    }
    s_idlePower_mW = sum / ENERGY_REPEATS;
    report::line("META,idle_power_mW,%.2f", s_idlePower_mW);

    /* 2) CPU-only crypto loops */
    for (size_t c = 0; c < ARRAY_LEN(ENERGY_CPU_CIPHERS); c++) {
        if (!ciphers::available(ENERGY_CPU_CIPHERS[c])) continue;
        for (int r = 0; r < ENERGY_REPEATS; r++) {
            cpuWindow(ENERGY_CPU_CIPHERS[c], r);
        }
    }

    /* 3) Realistic MQTT publishing */
    for (size_t c = 0; c < ARRAY_LEN(ENERGY_MQTT_CIPHERS); c++) {
        if (!ciphers::available(ENERGY_MQTT_CIPHERS[c])) continue;
        for (size_t s = 0; s < ARRAY_LEN(ENERGY_MQTT_SIZES); s++) {
            for (int r = 0; r < ENERGY_REPEATS; r++) {
                mqttWindow(ENERGY_MQTT_CIPHERS[c], ENERGY_MQTT_SIZES[s], r);
            }
        }
    }

    /* 4) Idle again at the end, to check the baseline did not drift */
    idleWindow(ENERGY_REPEATS);

    report::line("PHASE,energy,end");
    return true;
}

}  // namespace energy_bench
