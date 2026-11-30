# Analysis of Outcomes

**Project:** ChaCha20 Micro-Cryptography Benchmark — lightweight payload encryption on ESP32
**Research question:** What is the latency and battery-energy overhead of ChaCha20 encryption versus unencrypted MQTT payloads?
**Hardware actually used:** ESP32-D0WD-V3 dev board (CH340 USB-serial, USB-C), laptop running Mosquitto, phone Wi-Fi hotspot (2.4 GHz).
**Raw data:** `results/raw/serial_20261121_124644.csv` (main full run), `serial_20261121_121455.csv`, `serial_20261121_123139.csv` (extra crypto runs). Tables and plots: `results/summary.md`, `results/plots/`. Energy (simulated): `results/simulation/`.

---

## 1. Summary

| Goal | Status | Comment |
|---|---|---|
| G1 — own ChaCha20 / Poly1305 / AEAD implementation + tests | **Achieved** | RFC 8439 test vectors pass (9/9 Unity tests), 500 random messages match `pyca/cryptography` byte-for-byte; on-device self-test PASS for every mode. |
| G2 — clock-cycle benchmark of encryption | **Achieved** | `ESP.getCycleCount()`, 20 warm-up + 200 measured runs per size, 7 sizes 16–1024 B. |
| G3 — compare with hardware AES-128 | **Achieved** | AES-128-CTR and AES-128-GCM through mbedTLS with the ESP32 AES accelerator. |
| G4 — MQTT latency overhead | **Achieved** | 1200 messages, 0 lost, RSSI −51 dBm. |
| G5 — energy overhead | **Achieved in simulation** (not measured) | No INA219/INA226 sensor was available. With the instructor's approval Phase 3 was done in simulation: datasheet current model + measured encryption times + virtual INA219 (`simulation/`, section 5). Firmware and wiring for a real sensor are ready. |
| G6 — interoperability with a PC library | **Achieved** | `tools/decrypt_monitor.py` decrypts ESP32 messages live with Python `cryptography`; changing the topic → `TAG INVALID`. |
| G7 — documented, reproducible repository | **Achieved** | README, setup guide, wiring diagrams, BOM, analysis script, 3D enclosure. |

| Hypothesis | Result |
|---|---|
| **H1** — encrypting a 64 B payload takes tens of µs and is < 1 % of the MQTT round-trip | **Confirmed.** 39 µs for ChaCha20-Poly1305 = ~0.3 % of a 13.5 ms round-trip. |
| **H2** — for small payloads software ChaCha20-Poly1305 ≥ hardware AES-GCM; for large payloads AES is faster | **Partly confirmed.** The first half is true, the second half is **false**: software ChaCha20-Poly1305 was faster than hardware AES-128-GCM at **every** size (2.3× at 64 B, 2.4× at 1024 B). |
| **H3** — energy overhead is dominated by the +28 bytes on air, not by computation; < 5 % | **Depends on the Wi-Fi rate (simulation).** At 1 Mbps the extra bytes cause 98 % of the overhead (H3 true); at 54 Mbps the CPU causes 66 % (H3 false). Of the total energy per message the overhead is 0.01 % (< 5 %, true); of the active energy above idle it is +10 % (> 5 %). |

---

## 2. Cryptography benchmark (Phase 1)

CPU at 240 MHz, compiled with `-O2`. Median of 200 runs, `seal` (encrypt + tag).

| Payload | Mode | Median cycles | Time, µs | Cycles / byte | Throughput, MB/s |
|---|---|---:|---:|---:|---:|
| 64 B | ChaCha20 (no auth) | 3 002 | 12.5 | 46.9 | 5.1 |
| 64 B | ChaCha20-Poly1305 | 9 401 | 39.2 | 146.9 | 1.6 |
| 64 B | AES-128-CTR (HW) | 5 220 | 21.8 | 81.6 | 2.9 |
| 64 B | AES-128-GCM (HW) | 21 396 | 89.2 | 334.3 | 0.7 |
| 1024 B | ChaCha20 (no auth) | 45 047 | 187.7 | 44.0 | 5.5 |
| 1024 B | ChaCha20-Poly1305 | 76 048 | 316.9 | 74.3 | 3.2 |
| 1024 B | AES-128-CTR (HW) | 55 260 | 230.3 | 54.0 | 4.4 |
| 1024 B | AES-128-GCM (HW) | 180 573 | 752.4 | 176.3 | 1.4 |

Full table for all sizes (16, 32, 64, 128, 256, 512, 1024 B) and `open` (decrypt + verify): `results/crypto_summary.csv`, plots `crypto_time_vs_size.png`, `crypto_cycles_per_byte.png`.

**Observations**

1. **Software ChaCha20 beats the hardware AES accelerator.** Even plain ChaCha20 is faster than hardware AES-128-CTR (1.7× at 64 B, 1.2× at 1024 B).
2. **AES-GCM is the slowest mode.** The ESP32 accelerates only the AES block function. GHASH (the GCM authentication) is computed in software, and every 16-byte block has to be written to and read from the accelerator registers through the driver. So "hardware AES" on the classic ESP32 does not automatically mean "fast authenticated encryption".
3. **Poly1305 costs more than ChaCha20 for small messages.** At 64 B the authentication part is about two thirds of the total time (3 002 → 9 401 cycles), because of fixed costs: deriving the one-time Poly1305 key (one extra ChaCha20 block) and processing the length block. For 1024 B the cost per byte drops from 147 to 74 cycles/byte.
4. **Fixed overhead dominates small payloads** for every mode — typical IoT payloads (tens of bytes) are exactly in that region.

## 3. MQTT latency (Phase 2)

ESP32 → Mosquitto on the laptop → echo back to ESP32. 100 messages per mode and size after 10 warm-up messages; 1200 messages in total, **0 lost**, RSSI −51 dBm. RTT is measured from the start of encryption to the arrival of the echo.

| Payload | Plain RTT | ChaCha20-Poly1305 RTT | AES-128-GCM RTT |
|---|---:|---:|---:|
| 64 B | 13.4 ms | 13.5 ms (+0.1 ms) | 13.9 ms (+0.5 ms) |
| 1024 B | 33.6 ms | 34.5 ms (+0.9 ms) | 35.8 ms (+2.2 ms) |

(Medians. Full table incl. 16 and 256 B, p95 and max: `results/mqtt_summary.csv`, plots `mqtt_rtt.png`, `mqtt_crypto_share.png`.)

**Share of cryptography in the round-trip**

| Payload | ChaCha20-Poly1305 encryption / RTT | AES-128-GCM encryption / RTT |
|---|---:|---:|
| 64 B | 45 µs / 13.5 ms ≈ **0.3 %** | 89 µs / 13.9 ms ≈ 0.6 % |
| 1024 B | 317 µs / 34.5 ms ≈ **0.9 %** | 752 µs / 35.8 ms ≈ 2.1 % |

**Conclusion:** the network (Wi-Fi + broker + TCP) costs milliseconds, encryption costs tens to hundreds of microseconds. For latency, encrypting MQTT payloads with ChaCha20-Poly1305 is practically free. The RTT differences between modes are slightly larger than the pure encryption time; the rest comes from the 28 extra bytes per message and normal Wi-Fi jitter (the p95 values overlap).

## 4. Security properties that were verified

- Message format: `nonce (12 B) | ciphertext | tag (16 B)` → +28 bytes per message.
- The MQTT topic is used as AAD: a message copied to another topic is rejected (`TAG INVALID` in the decrypt monitor).
- Any changed byte in the ciphertext or tag → rejected (tamper test in the self-test).
- Nonce = 4 random bytes chosen at boot + 64-bit counter, so a nonce is never reused within one boot.
- The broker only ever sees ciphertext — this is end-to-end payload protection, independent of TLS.

## 5. Energy (Phase 3) — done in simulation

**Why simulation.** The ESP32 can count its own clock cycles (time), but it cannot measure its own supply current — that needs a shunt resistor and a precision amplifier/ADC, which is exactly what the INA219 is. The module was not available in any shop in the city, and ordering online would take 7–12 days. With the instructor's approval the energy phase was replaced by a simulation. **All numbers in this section are simulated, not measured.**

**How the simulation works** (`simulation/energy_sim.py`, details in `simulation/README.md`):

1. *Inputs measured on the real board:* median clock cycles of every encryption mode (section 2).
2. *Current model from the ESP32 datasheet:* Wi-Fi listening 97 mA, +19 mA for a busy CPU core, Wi-Fi TX 190 mA (54 Mbps) / 240 mA (1 Mbps), plus board overhead; 5 V supply. Time resolution 5 µs.
3. *The firmware's Phase-3 schedule:* idle window, CPU-only encryption loop, MQTT at 10 messages/s, 10 s windows, 3 repeats, final idle.
4. *A virtual INA219* configured like `power_monitor.cpp` (0.1 Ω, 12-bit, 8-sample averaging = 4.26 ms, 0.1 mA LSB, noise), read every 2 ms, energy integrated as E += V·I·dt exactly like `energy_bench.cpp`.

The simulation computes every window twice: the exact ("true") energy and what the INA219 would have reported. Deterministic (seed 2026), reproducible with `py simulation\energy_sim.py`.

**Results (simulated)**

Idle with Wi-Fi + MQTT connected: 109 mA, 540 mW at the 5 V input.

| 64-byte message, 802.11g 54 Mbps | Encryption CPU | MQTT stack CPU | Radio TX | Total above idle | Overhead vs plain |
|---|---:|---:|---:|---:|---:|
| Plain | 0 µJ | 33.0 µJ | 22.8 µJ | 55.7 µJ | — |
| ChaCha20-Poly1305 | 3.7 µJ | 33.0 µJ | 24.7 µJ | 61.3 µJ | **+5.6 µJ (+10 %)** |
| AES-128-GCM (HW) | 8.4 µJ | 33.0 µJ | 24.7 µJ | 66.0 µJ | +10.3 µJ (+18.5 %) |

| Where does the overhead come from (64 B)? | ChaCha20-Poly1305 | AES-128-GCM |
|---|---|---|
| 802.11g 54 Mbps | +5.6 µJ: 66 % CPU, 34 % extra bytes | +10.3 µJ: 82 % CPU, 18 % extra bytes |
| 802.11b 1 Mbps | +167 µJ: 2 % CPU, 98 % extra bytes | +172 µJ: 5 % CPU, 95 % extra bytes |

1024-byte messages: +33.6 µJ (ChaCha20-Poly1305) and +74.7 µJ (AES-GCM) per message at 54 Mbps. Full tables: `results/simulation/summary.md`; plots: `results/simulation/plots/`.

**Interpretation**

1. *Total energy:* staying connected costs 540 mW, i.e. 54 mJ per message at 10 messages/s. Encryption adds 5.6 µJ — **0.01 % of the total**. Battery impact: 0.42 mAh per 1 million messages (2000 mAh @ 3.7 V reference).
2. *Active energy only:* the overhead is +10 % (ChaCha20-Poly1305) and +18.5 % (AES-GCM) — ChaCha20-Poly1305 is also the more energy-efficient choice, following directly from its shorter CPU time.
3. *H3 depends on the Wi-Fi rate.* At a fast rate (54 Mbps) 28 extra bytes take only ~4 µs on air, so computation dominates. At a slow rate (1 Mbps, weak signal) every byte costs 8 µs of transmission and the extra bytes dominate.
4. *Would the INA219 have worked?* For the CPU-loop test the virtual INA219 matches the true energy within ~1 %. For MQTT at 10 messages/s the drift between windows gives up to ±87 µJ per message, which is larger than the encryption overhead itself (5.6 µJ). **The planned INA219 method could not have resolved the per-message overhead** — this is an important result of the simulation: a real measurement needs a much higher message rate, many more repeats, or a dedicated instrument (Nordic PPK2, Joulescope).

**What is ready for a real measurement.** Register-level INA219/INA226 driver (`power_monitor.cpp`), energy benchmark (`energy_bench.cpp`), wiring for an MB102 breadboard supply (`hardware/wiring/`). Without the sensor the firmware prints `ENERGY_SKIP`; with a sensor connected Phase 3 runs with no code changes.

## 6. Limitations

- Single board, single Wi-Fi environment (phone hotspot, RSSI −51 dBm); results on a busy network will have higher and noisier RTT.
- Only the classic ESP32 was tested. ESP32-S3/C3 have a different AES/GCM accelerator and may change the AES results.
- The mbedTLS ChaCha20-Poly1305 implementation is disabled in the Arduino-ESP32 core, so it could not be compared.
- Keys are pre-shared (compiled in); there is no key exchange or rotation. The nonce counter restarts at every boot (protected only by the random 4-byte prefix).
- Energy is simulated, not measured (section 5): datasheet currents and several assumptions (board overhead, stack time, noise); absolute values may be off by tens of percent.

## 7. What I would improve

1. Replace the simulation with a real measurement: INA219/INA226 for the CPU test, a Nordic PPK2 / Joulescope for per-message energy.
2. Test a realistic battery node: deep sleep → wake → encrypt → publish → sleep, and report battery life in days.
3. Optimise ChaCha20 (process several blocks at once, place hot functions in IRAM) or compare with libsodium.
4. Add X25519 key exchange, key rotation and a nonce counter stored in NVS.
5. Repeat the test on ESP32-S3/C3 and over ESP-NOW / ESP-WIFI-MESH.

## 8. Conclusion

On the ESP32, a software ChaCha20-Poly1305 implementation written from RFC 8439 encrypts a typical 64-byte IoT payload in about 39 µs. This is less than 1 % of an MQTT round-trip and 2.3× faster than AES-128-GCM using the hardware AES accelerator. For latency, end-to-end payload encryption is effectively free, and ChaCha20-Poly1305 is the better choice than AES-GCM on this chip. The energy part was done in simulation because the current sensor was unavailable: encryption adds about 0.01 % to the total energy of a message (+10 % of the active energy for ChaCha20-Poly1305, +18.5 % for AES-GCM), and whether the CPU or the extra bytes dominate depends on the Wi-Fi rate. The simulation also showed that a real measurement needs a better instrument than the INA219; the measurement code and wiring are ready.
