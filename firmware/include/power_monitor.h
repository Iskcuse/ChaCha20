/**
 * @file power_monitor.h
 * @brief Minimal INA219 / INA226 driver + background energy integrator.
 *
 * The sensor sits in the + supply line of the ESP32 (high-side shunt), so it
 * sees the current of the whole board. A FreeRTOS task on core 0 reads
 * current and voltage every POWER_SAMPLE_PERIOD_MS and integrates
 *
 *     E = sum( V * I * dt )
 *
 * while a measurement window is open. The benchmarks run on core 1.
 */
#ifndef POWER_MONITOR_H
#define POWER_MONITOR_H

#include <stdint.h>

namespace power {

struct Window {
    uint32_t durationMs = 0;
    uint32_t samples = 0;
    double energy_mJ = 0;    ///< integrated energy
    double avgPower_mW = 0;  ///< energy / duration
    double avgCurrent_mA = 0;
    double avgVoltage_V = 0;
    float minCurrent_mA = 0;
    float maxCurrent_mA = 0;
};

/** Detect the sensor on I2C, configure it, start the sampling task. */
bool begin();

/** "INA219", "INA226" or "none". */
const char *sensorName();

/** One direct reading. Used by the sampling task; after begin() do not call
 *  it from other tasks (use a short window instead). */
bool read(float &busVoltage_V, float &current_mA);

/** Start a measurement window (resets the accumulators). */
void windowBegin();

/** Close the window and return its totals. */
Window windowEnd();

}  // namespace power

#endif  // POWER_MONITOR_H
