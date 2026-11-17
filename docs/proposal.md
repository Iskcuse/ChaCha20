# Original Project Proposal

**Project:** ChaCha20 Micro-Cryptography Benchmark on the ESP32
**Topic area:** Mesh & common - lightweight payload encryption
**Author:** Iskhak Asanov
**Course:** Electronic components and circuits
**Date:** 11 November 2026

---

## 1. Motivation

Small IoT nodes often send sensor data over MQTT as plain text. Anyone on the
same network or with access to the broker can read and even change those
messages. Transport encryption (TLS) protects the connection, but it is heavy
for a microcontroller, needs certificates, and ends at the broker - the broker
itself still sees the plaintext.

An alternative is to encrypt only the **payload**, end to end, with a
lightweight cipher. **ChaCha20** (RFC 8439) is designed to be fast in pure
software, and together with **Poly1305** it also detects tampering. The ESP32,
however, has a hardware accelerator for **AES** but not for ChaCha20. So the
practical question for a developer is: *how much does payload encryption
actually cost on this chip, in time and in battery energy?*

## 2. Research question

> **What is the latency and battery-energy overhead of ChaCha20 encryption
> compared with unencrypted MQTT payloads on an ESP32?**

Sub-questions:

1. How many CPU cycles does ChaCha20 / ChaCha20-Poly1305 need per message, for
   typical IoT payload sizes (16 B - 1 KB)?
2. How does software ChaCha20 compare with hardware-accelerated AES on the same
   chip?
3. What share of the end-to-end MQTT latency is caused by encryption?
4. How much extra energy does an encrypted message cost, and what does that mean
   for battery life?

## 3. Hypotheses

* **H1** - Encrypting a small payload (64 B) with ChaCha20-Poly1305 takes tens
  of microseconds, which is less than 1 % of a Wi-Fi MQTT round trip
  (milliseconds).
* **H2** - For small payloads, software ChaCha20-Poly1305 is as fast as or
  faster than hardware AES-GCM, because each hardware call has a fixed setup
  cost; for large payloads hardware AES wins.
* **H3** - The energy overhead per message is dominated by the 28 extra bytes
  on the radio (nonce + tag), not by the computation, and stays below 5 % of
  the energy of an unencrypted message.

## 4. Goals

| # | Goal | Measurable success criterion |
|---|---|---|
| G1 | Implement ChaCha20 and ChaCha20-Poly1305 for the ESP32 | Passes all RFC 8439 test vectors (unit tests) |
| G2 | Clock-cycle micro-benchmark | Median cycles for 4+ ciphers x 7 payload sizes, 200 runs each |
| G3 | Compare against hardware AES (CTR and GCM) | Same benchmark, same sizes, mbedTLS on ESP32 AES hardware |
| G4 | MQTT end-to-end latency, plain vs encrypted | 100 round trips per cipher and size, median and p95 |
| G5 | Energy per message, plain vs encrypted | INA219 measurement, 3 repeats per configuration |
| G6 | Interoperability | Messages from the ESP32 decrypted by an independent library on the PC |
| G7 | Reproducible, documented repository | README, wiring diagram, photos, analysis script, enclosure CAD |

## 5. Method

**Hardware:** ESP32 DevKit V1 (dual-core Xtensa LX6, 240 MHz), INA219 high-side
current sensor (0.1 ohm shunt), laptop running the Mosquitto broker, 2.4 GHz
Wi-Fi.

**Ciphers compared:** none (baseline), ChaCha20, ChaCha20-Poly1305 (own C
implementation of RFC 8439), AES-128-CTR and AES-128-GCM (mbedTLS using the
ESP32 AES accelerator), and mbedTLS ChaCha20-Poly1305 if the core includes it.

**Phase 1 - computation.** Before Wi-Fi is started, each cipher encrypts and
decrypts payloads of 16, 32, 64, 128, 256, 512 and 1024 bytes, 200 times each
after 20 warm-up runs. Time is read from the CPU cycle counter (CCOUNT), so the
resolution is one clock cycle (4.2 ns).

**Phase 2 - latency.** The ESP32 publishes to a topic it is subscribed to; the
broker sends each message back. The time from "start encryption" to "echo
received", plus decryption time, is the end-to-end latency. 100 messages per
cipher and size, payloads 16 / 64 / 256 / 1024 B, Wi-Fi power saving off.

**Phase 3 - energy.** The board is powered through the INA219 from a 5 V
supply. A background task samples current and voltage every 2 ms and integrates
energy over 10-second windows: idle (baseline), CPU-only encryption loops, and
realistic publishing at 10 messages/s. Energy per message *above idle* is
compared between plain and encrypted payloads. Each window is repeated 3 times.

**Analysis.** A Python script parses the logs, computes medians, percentiles,
means and standard deviations, and draws the plots.

## 6. Timeline

| Dates | Work |
|---|---|
| 11 Nov | Proposal, repository structure |
| 12 Nov | ChaCha20 / Poly1305 library + unit tests |
| 13 Nov | Crypto micro-benchmark on the board |
| 14-15 Nov | MQTT latency benchmark, broker setup, decrypt monitor |
| 16-17 Nov | Current sensor wiring, energy benchmark, measurements |
| 18 Nov | Analysis script, plots |
| 19 Nov | Enclosure design and 3D print |
| 20-21 Nov | Photos, video, results in README |
| 22 Nov | Final analysis, PDF, submission |
| **23 Nov** | **Deadline** |

## 7. Risks and mitigations

| Risk | Mitigation |
|---|---|
| INA219 resolution (~0.1 mA) too coarse for one encryption | Measure long loops (thousands of operations) and divide; report energy *above idle* |
| Wi-Fi jitter hides the crypto overhead | Use the median and p95 of 100 messages; measure crypto time separately with cycles |
| University Wi-Fi blocks device-to-device traffic | Use a phone hotspot |
| ChaCha20 not enabled in the Arduino mbedTLS build | Own RFC 8439 implementation, verified with test vectors |
| Parts arrive late | Phase 1 needs only the board; the sensor is used in Phase 3 only |

## 8. Deliverables

1. GitHub repository: firmware, unit tests, scripts, raw data, plots, wiring
   diagram, photos, enclosure CAD/STL, documentation.
2. Video demonstration (2-5 minutes).
3. This proposal plus the analysis of outcomes (`docs/analysis.md`), as a PDF.
