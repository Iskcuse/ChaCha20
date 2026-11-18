/**
 * @file crypto_bench.cpp
 * @brief Phase 1 - clock-cycle micro-benchmark of every cipher.
 *
 * For each (cipher, payload size) we time CRYPTO_ITERATIONS calls of seal()
 * (encrypt) and open() (verify + decrypt) with the Xtensa CCOUNT register,
 * which counts every CPU clock. Output rows:
 *
 *   CRYPTO,<cipher>,<op>,<size>,<n>,<cyc_min>,<cyc_median>,<cyc_mean>,<cyc_p95>,
 *          <cyc_max>,<us_median>,<cycles_per_byte>,<mbytes_per_s>
 */
#include <Arduino.h>

#include "benchmarks.h"
#include "ciphers.h"
#include "config.h"
#include "report.h"
#include "stats.h"

#if __has_include("esp_random.h")
#include "esp_random.h"
#else
#include "esp_system.h"
#endif

uint32_t cpuCycles()
{
    return ESP.getCycleCount();
}

namespace {

constexpr size_t MAX_SIZE = 1024;
uint8_t s_in[MAX_SIZE];
uint8_t s_wire[MAX_SIZE + ciphers::MAX_OVERHEAD];
uint8_t s_back[MAX_SIZE + ciphers::MAX_OVERHEAD];
uint32_t s_cycles[CRYPTO_ITERATIONS];
const char AAD[] = "bench/" DEVICE_ID "/crypto";
const size_t AAD_LEN = sizeof(AAD) - 1;

void emitRow(const char *cipher, const char *op, size_t size, uint32_t mhz)
{
    Stats st = computeStats(s_cycles, CRYPTO_ITERATIONS);
    const double usMedian = (double)st.median / mhz;
    const double cpb = (double)st.median / (double)size;
    const double mbps = (double)size / usMedian;  // bytes per microsecond == MB/s
    report::line("CRYPTO,%s,%s,%u,%u,%lu,%lu,%.1f,%lu,%lu,%.2f,%.2f,%.3f",
                 cipher, op, (unsigned)size, (unsigned)st.n,
                 (unsigned long)st.min, (unsigned long)st.median, st.mean,
                 (unsigned long)st.p95, (unsigned long)st.max, usMedian, cpb, mbps);
}

}  // namespace

namespace crypto_bench {

void run()
{
    const uint32_t mhz = getCpuFrequencyMhz();
    report::line("PHASE,crypto,start");

    /* Cost of reading the counter itself (subtract mentally from tiny results). */
    for (int i = 0; i < CRYPTO_ITERATIONS; i++) {
        const uint32_t c0 = cpuCycles();
        const uint32_t c1 = cpuCycles();
        s_cycles[i] = c1 - c0;
    }
    Stats ov = computeStats(s_cycles, CRYPTO_ITERATIONS);
    report::line("META,cycle_counter_overhead_cycles,%lu", (unsigned long)ov.median);

    esp_fill_random(s_in, sizeof(s_in));

    report::line("#COLUMNS,CRYPTO,cipher,op,size,n,cyc_min,cyc_median,cyc_mean,cyc_p95,"
                 "cyc_max,us_median,cycles_per_byte,mbytes_per_s");

    for (size_t c = 0; c < (size_t)CipherId::COUNT; c++) {
        const CipherId id = (CipherId)c;
        if (!ciphers::available(id)) {
            continue;
        }
        const char *name = ciphers::info(id).name;
        digitalWrite(STATUS_LED_PIN, HIGH);

        for (size_t s = 0; s < ARRAY_LEN(CRYPTO_SIZES); s++) {
            const size_t size = CRYPTO_SIZES[s];
            size_t wireLen = 0;

            /* ---- seal (encrypt) ---- */
            for (int i = 0; i < CRYPTO_WARMUP; i++) {
                wireLen = ciphers::seal(id, (const uint8_t *)AAD, AAD_LEN, s_in, size, s_wire);
            }
            for (int i = 0; i < CRYPTO_ITERATIONS; i++) {
                const uint32_t c0 = cpuCycles();
                wireLen = ciphers::seal(id, (const uint8_t *)AAD, AAD_LEN, s_in, size, s_wire);
                const uint32_t c1 = cpuCycles();
                s_cycles[i] = c1 - c0;  // unsigned maths handles counter wrap-around
            }
            emitRow(name, "seal", size, mhz);

            /* ---- open (verify + decrypt) the last sealed message ---- */
            bool ok = true;
            for (int i = 0; i < CRYPTO_WARMUP; i++) {
                ciphers::open(id, (const uint8_t *)AAD, AAD_LEN, s_wire, wireLen, s_back);
            }
            for (int i = 0; i < CRYPTO_ITERATIONS; i++) {
                const uint32_t c0 = cpuCycles();
                const int r = ciphers::open(id, (const uint8_t *)AAD, AAD_LEN, s_wire, wireLen, s_back);
                const uint32_t c1 = cpuCycles();
                s_cycles[i] = c1 - c0;
                ok &= (r == (int)size);
            }
            ok &= memcmp(s_back, s_in, size) == 0;
            emitRow(name, "open", size, mhz);
            if (!ok) {
                report::line("ERROR,crypto,%s,%u,decrypt_mismatch", name, (unsigned)size);
            }
        }
        digitalWrite(STATUS_LED_PIN, LOW);
    }
    report::line("PHASE,crypto,end");
}

}  // namespace crypto_bench
