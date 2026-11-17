# ESP32 ChaCha20 Micro-Cryptography Benchmark

**What is the latency and battery-energy overhead of ChaCha20 encryption
compared with unencrypted MQTT payloads on an ESP32?**

This project measures it. An ESP32 encrypts MQTT payloads with
ChaCha20-Poly1305 (and, for comparison, with hardware-accelerated AES-128),
times every operation with the CPU clock-cycle counter, measures the full MQTT
round trip through a broker, and measures the board's energy with an INA219
current sensor.

![Test bench](docs/images/bench_overview.jpg)

| | |
|---|---|
| Video demonstration | <!-- TODO: YouTube / Google Drive link --> |
| Original proposal | [docs/proposal.md](docs/proposal.md) |
| Analysis of outcomes | [docs/analysis.md](docs/analysis.md) |
| Full results | [results/summary.md](results/summary.md) |
| Setup / replication guide | [docs/setup.md](docs/setup.md) |

---

## Why this question

* MQTT payloads are plain text by default; the broker and anyone on the network
  can read or modify them.
* **ChaCha20** (RFC 8439) is built to be fast in software. **Poly1305** adds a
  16-byte tag so tampering is detected.
* The ESP32 has an **AES hardware accelerator but no ChaCha20 hardware**. Is
  software ChaCha20 still cheap enough? How does it compare with hardware AES?

## How it works

```
                 seal()                          broker                 open()
 [payload] --> nonce | ciphertext | tag --> Wi-Fi --> Mosquitto --> Wi-Fi --> [payload]
   N bytes          N + 28 bytes                                         verify tag first
```

The firmware runs three phases after boot and prints CSV rows:

| Phase | Measures | How |
|---|---|---|
| 1 Crypto | CPU cycles per encrypt / decrypt | `CCOUNT` cycle counter, 200 runs x 7 sizes x every available mode, Wi-Fi off |
| 2 MQTT | End-to-end latency | ESP32 subscribes to its own topic; broker echoes each message; 100 msgs x 4 sizes x 3 modes |
| 3 Energy | Energy per operation / message | INA219 sampled every 2 ms by a task on core 0, integrated over 10 s windows; idle baseline subtracted |

**Modes compared**

| Mode | Implementation | Integrity | Bytes added |
|---|---|---|---|
| `plain` | none (baseline) | no | 0 |
| `chacha20` | own C code (RFC 8439) | no | 12 |
| `chacha20-poly1305` | own C code (RFC 8439) | yes | 28 |
| `mbedtls-chachapoly` | mbedTLS (if enabled in the core) | yes | 28 |
| `aes128-ctr` | mbedTLS + ESP32 AES hardware | no | 12 |
| `aes128-gcm` | mbedTLS + ESP32 AES hardware | yes | 28 |

For the authenticated modes the MQTT topic is used as associated data, so a
message copied to another topic is rejected. The nonce is 4 random bytes chosen
at boot plus a 64-bit message counter, so it never repeats within a run.

The ChaCha20-Poly1305 library (`firmware/lib/chacha20poly1305`) is verified
against the RFC 8439 test vectors and random vectors generated with the
independent pyca/cryptography library (`pio test -e native`), and with a
self-test on every boot. `tools/decrypt_monitor.py` decrypts the ESP32's
messages live on the PC, which shows the two implementations interoperate.

## Results

| Encryption time vs payload size | MQTT round-trip time |
|---|---|
| ![crypto](results/plots/crypto_time_vs_size.png) | ![rtt](results/plots/mqtt_rtt.png) |
| **Energy per MQTT message** | **Crypto share of the round trip** |
| ![energy](results/plots/energy_per_message.png) | ![share](results/plots/mqtt_crypto_share.png) |

Raw logs: [`results/raw/`](results/raw/). Summary tables:
[`crypto_summary.csv`](results/crypto_summary.csv),
[`mqtt_summary.csv`](results/mqtt_summary.csv),
[`energy_summary.csv`](results/energy_summary.csv).

## Hardware

| Part | Qty |
|---|---|
| ESP32 DevKit V1 (ESP32-WROOM-32) | 1 |
| INA219 (or INA226) current sensor, 0.1 ohm shunt | 1 |
| USB data cable, jumper wires | - |
| 5 V bench supply (energy phase) | 1 |
| 3D-printed enclosure | 1 |

Full list: [hardware/BOM.md](hardware/BOM.md)

![Wiring](hardware/wiring/wiring_diagram.png)

**Setup A** (Phases 1-2): ESP32 on USB. **Setup B** (Phase 3): the board is
powered *through* the INA219 shunt from a 5 V supply, USB unplugged, results
sent over MQTT. Details: [docs/setup.md](docs/setup.md).

### 3D-printed enclosure

A parametric OpenSCAD case (base + lid) holds both boards, routes the wires
under the PCBs and leaves the USB port and the sensor terminal accessible.
Source and STL files: [hardware/enclosure/](hardware/enclosure/).


## Quick start

```bash
# 1. tools
pip install -r tools/requirements.txt
mosquitto -c docs/mosquitto.conf -v                 # broker on the laptop

# 2. configure
cp firmware/include/secrets.example.h firmware/include/secrets.h
python tools/make_keys.py                           # paste keys + Wi-Fi + broker IP into secrets.h

# 3. test, build, flash
cd firmware
pio test -e native                                  # RFC 8439 unit tests on the PC
pio run -e esp32dev -t upload
cd ..

# 4. record + analyse
python tools/serial_logger.py --port COM5           # press EN on the board
python analysis/analyze.py                          # -> results/summary.md + plots
```

Step-by-step guide with troubleshooting: [docs/setup.md](docs/setup.md).

## Repository structure

```
esp32-chacha20-mqtt-benchmark/
├── firmware/                    PlatformIO project (open this folder in the IDE)
│   ├── platformio.ini
│   ├── include/                 config.h (all settings), secrets.example.h, headers
│   ├── src/                     main, ciphers, crypto/mqtt/energy benchmarks, INA219 driver
│   ├── lib/chacha20poly1305/    ChaCha20, Poly1305, AEAD (RFC 8439) in portable C
│   └── test/test_rfc8439/       unit tests + generated test vectors
├── tools/                       serial/MQTT loggers, live decrypt monitor, key + vector generators
├── analysis/analyze.py          logs -> tables + plots
├── results/                     raw logs, summary tables, plots
├── hardware/                    BOM, wiring diagram, 3D enclosure (OpenSCAD + STL)
└── docs/                        proposal, analysis, setup guide, photos, broker config
```

## Limitations

* The INA219 averages over ~5 ms, so a single encryption (microseconds) cannot be
  seen directly; energy per operation is derived from long loops and windows.
* The board's current includes the voltage regulator and the USB-serial chip;
  they add a constant offset that is removed by subtracting the idle baseline.
* Keys are pre-shared constants and the nonce counter restarts on reboot (with a
  random prefix). This is fine for a benchmark, not for a product.
* Wi-Fi conditions vary; RSSI is logged with every run (`META,wifi_rssi_dbm`).

## Author and contributions

Individual project by Asanov Iskhak: design, firmware,
measurements, analysis, enclosure and documentation.

## References

* RFC 8439 - ChaCha20 and Poly1305 for IETF Protocols, https://www.rfc-editor.org/rfc/rfc8439
* Espressif, ESP32 Technical Reference Manual (AES accelerator, CCOUNT), https://www.espressif.com/en/support/documents/technical-documents
* Mbed TLS, https://github.com/Mbed-TLS/mbedtls
* PubSubClient (MQTT for Arduino), https://github.com/knolleary/pubsubclient
* Texas Instruments INA219 / INA226 datasheets, https://www.ti.com
* Eclipse Mosquitto, https://mosquitto.org

## Project status (progress submission, 13 Nov 2026)

This repository is a work in progress. Some links in this README point to
files that do not exist yet and will be added before the final submission:

| Missing for now | Will contain | Planned |
|---|---|---|
| `docs/images/` | Photos of the test bench and wiring | after the hardware is bought |
| `results/plots/`, `results/summary.md` | Plots and tables from the measurements | 19 Nov |
| `firmware/src/mqtt_bench.cpp`, `energy_bench.cpp`, `power_monitor.cpp` | MQTT latency and energy benchmarks | 15-18 Nov |
| `docs/setup.md` | Step-by-step replication guide | 18 Nov |
| `docs/analysis.md` | Analysis of outcomes | 22 Nov |
| `hardware/enclosure/` | 3D-printed enclosure (OpenSCAD + STL) | 20 Nov |
| Video link | Video demonstration | 22 Nov |

Already done: proposal, ChaCha20-Poly1305 library with RFC 8439 unit tests
(9/9 passing), clock-cycle benchmark firmware, wiring schematic and bill of
materials.

## License

MIT - see [LICENSE](LICENSE).
