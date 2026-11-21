/**
 * @file power_monitor.cpp
 *
 * Register-level driver (no extra library needed) for the two most common
 * current-sensor breakout boards:
 *
 *            shunt-voltage LSB  bus-voltage LSB  max bus   ID register 0xFE
 *   INA219   10 uV              4 mV             26 V      (none)
 *   INA226   2.5 uV             1.25 mV          36 V      0x5449 ("TI")
 *
 * current = shunt voltage / SHUNT_OHMS. With a 0.1 ohm shunt the resolution is
 * 0.1 mA (INA219) or 0.025 mA (INA226); averaging inside the chip and many
 * samples per window improve the effective resolution further.
 */
#include "power_monitor.h"

#include <Arduino.h>
#include <Wire.h>
#include <esp_timer.h>

#include "config.h"

namespace {

enum class Chip { NONE, INA219, INA226 };
Chip s_chip = Chip::NONE;

/* Accumulators shared between the sampling task (core 0) and the benchmark
 * code (core 1), protected by a spinlock. */
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
bool s_active = false;
int64_t s_windowStartUs = 0;
int64_t s_lastSampleUs = 0;
double s_energy_mJ = 0;
double s_sumCurrent = 0;
double s_sumVoltage = 0;
uint32_t s_samples = 0;
float s_minCurrent = 0;
float s_maxCurrent = 0;

bool writeReg(uint8_t reg, uint16_t value)
{
    Wire.beginTransmission(POWER_SENSOR_ADDR);
    Wire.write(reg);
    Wire.write((uint8_t)(value >> 8));
    Wire.write((uint8_t)(value & 0xff));
    return Wire.endTransmission() == 0;
}

bool readReg(uint8_t reg, uint16_t &value)
{
    Wire.beginTransmission(POWER_SENSOR_ADDR);
    Wire.write(reg);
    if (Wire.endTransmission() != 0) {
        return false;
    }
    if (Wire.requestFrom((int)POWER_SENSOR_ADDR, 2) != 2) {
        return false;
    }
    const uint8_t hi = Wire.read();
    const uint8_t lo = Wire.read();
    value = (uint16_t)((hi << 8) | lo);
    return true;
}

void samplerTask(void *)
{
    for (;;) {
        float v = 0, i = 0;
        if (power::read(v, i)) {
            const int64_t now = esp_timer_get_time();
            portENTER_CRITICAL(&s_mux);
            if (s_active) {
                const double dt_s = (double)(now - s_lastSampleUs) * 1e-6;
                s_energy_mJ += (double)v * (double)i * dt_s;  // V * mA * s = mJ
                s_sumCurrent += i;
                s_sumVoltage += v;
                if (s_samples == 0 || i < s_minCurrent) s_minCurrent = i;
                if (s_samples == 0 || i > s_maxCurrent) s_maxCurrent = i;
                s_samples++;
            }
            s_lastSampleUs = now;
            portEXIT_CRITICAL(&s_mux);
        }
        vTaskDelay(pdMS_TO_TICKS(POWER_SAMPLE_PERIOD_MS));
    }
}

}  // namespace

namespace power {

bool begin()
{
    Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN, 400000);

    Wire.beginTransmission(POWER_SENSOR_ADDR);
    if (Wire.endTransmission() != 0) {
        s_chip = Chip::NONE;
        return false;
    }

    uint16_t id = 0;
    if (readReg(0xFE, id) && id == 0x5449) {
        s_chip = Chip::INA226;
        /* 0x42DF: AVG = 4 samples, VBUS and VSHUNT conversion 588 us,
         * continuous shunt + bus  -> one new value about every 4.7 ms */
        writeReg(0x00, 0x42DF);
    } else {
        s_chip = Chip::INA219;
        /* 0x19DF: bus range 16 V, PGA /8 (+-320 mV), bus ADC 12-bit,
         * shunt ADC 8-sample average (4.26 ms), continuous shunt + bus */
        writeReg(0x00, 0x19DF);
    }
    delay(10);

    xTaskCreatePinnedToCore(samplerTask, "power", 4096, nullptr, 5, nullptr, 0);
    return true;
}

const char *sensorName()
{
    switch (s_chip) {
    case Chip::INA219: return "INA219";
    case Chip::INA226: return "INA226";
    default:           return "none";
    }
}

bool read(float &busVoltage_V, float &current_mA)
{
    uint16_t rawShunt = 0, rawBus = 0;
    if (s_chip == Chip::NONE || !readReg(0x01, rawShunt) || !readReg(0x02, rawBus)) {
        return false;
    }
    const int16_t shunt = (int16_t)rawShunt;  // signed two's complement
    if (s_chip == Chip::INA219) {
        const float shunt_mV = shunt * 0.01f;            // 10 uV per bit
        current_mA = shunt_mV / SHUNT_OHMS;              // mV / ohm = mA
        busVoltage_V = (float)(rawBus >> 3) * 0.004f;    // bits 15..3, 4 mV per bit
    } else {
        const float shunt_mV = shunt * 0.0025f;          // 2.5 uV per bit
        current_mA = shunt_mV / SHUNT_OHMS;
        busVoltage_V = (float)rawBus * 0.00125f;         // 1.25 mV per bit
    }
    return true;
}

void windowBegin()
{
    const int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&s_mux);
    s_windowStartUs = now;
    s_lastSampleUs = now;
    s_energy_mJ = 0;
    s_sumCurrent = 0;
    s_sumVoltage = 0;
    s_samples = 0;
    s_minCurrent = 0;
    s_maxCurrent = 0;
    s_active = true;
    portEXIT_CRITICAL(&s_mux);
}

Window windowEnd()
{
    const int64_t now = esp_timer_get_time();
    Window w;
    portENTER_CRITICAL(&s_mux);
    s_active = false;
    w.durationMs = (uint32_t)((now - s_windowStartUs) / 1000);
    w.samples = s_samples;
    w.energy_mJ = s_energy_mJ;
    w.avgCurrent_mA = s_samples ? s_sumCurrent / s_samples : 0;
    w.avgVoltage_V = s_samples ? s_sumVoltage / s_samples : 0;
    w.minCurrent_mA = s_minCurrent;
    w.maxCurrent_mA = s_maxCurrent;
    portEXIT_CRITICAL(&s_mux);
    w.avgPower_mW = w.durationMs ? w.energy_mJ / (w.durationMs / 1000.0) : 0;
    return w;
}

}  // namespace power
