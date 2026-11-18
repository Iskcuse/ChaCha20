/**
 * @file benchmarks.h
 * @brief The three measurement phases.
 */
#ifndef BENCHMARKS_H
#define BENCHMARKS_H

#include <stdint.h>

/** Read the CPU cycle counter (240 MHz -> 1 cycle = 4.17 ns). */
uint32_t cpuCycles();

namespace crypto_bench {
/** Phase 1: CPU cycles per seal()/open() for every cipher and payload size.
 *  Runs BEFORE Wi-Fi is started so no radio interrupts disturb the timing. */
void run();
}  // namespace crypto_bench

namespace mqtt_bench {
/** Phase 2: MQTT round-trip latency, plain vs. encrypted payloads. */
void run();
}  // namespace mqtt_bench

namespace energy_bench {
/** Phase 3: average current / energy per operation with an INA219/INA226.
 *  @return false if no current sensor was found. */
bool run();
}  // namespace energy_bench

#endif  // BENCHMARKS_H
