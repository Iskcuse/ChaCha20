# ESP32 ChaCha20 Micro-Cryptography Benchmark

**What is the latency and battery-energy overhead of ChaCha20 encryption
compared with unencrypted MQTT payloads on an ESP32?**

This project measures it. An ESP32 encrypts MQTT payloads with
ChaCha20-Poly1305 (and, for comparison, with hardware-accelerated AES-128),
times every operation with the CPU clock-cycle counter and measures the full
MQTT round trip through a broker. The energy phase was designed for an INA219
current sensor; because the sensor was not available it was done **in
simulation** (`simulation/`), driven by the encryption times measured on the
board.

![Test bench](docs/images/1_bench_overview.jpg)

| | |
|---|---|
| Video demonstration | [Demo video](https://drive.google.com/drive/folders/1QGtzFq4YXzsOW2W7cXnRzpO4Gp-kYJbD?usp=drive_link) |
| Original proposal | [docs/proposal.md](docs/proposal.md) |
| Analysis of outcomes | [docs/analysis.md](docs/analysis.md) |
| Full results | [results/summary.md](results/summary.md) · energy (simulated): [results/simulation/summary.md](results/simulation/summary.md) |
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
| 3 Energy | Energy per operation / message | INA219 sampled every 2 ms by a task on core 0, integrated over 10 s windows; idle baseline subtracted. **Done in simulation** (no sensor available): `simulation/energy_sim.py` |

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

## Results (ESP32 @ 240 MHz, measured 21 Nov 2026)

| 64-byte payload | Encrypt time | MQTT round-trip | Crypto share of RTT |
|---|---:|---:|---:|
| Plain (no encryption) | — | 13.4 ms | — |
| ChaCha20-Poly1305 (software, this repo) | **39 µs** | 13.5 ms | **~0.3 %** |
| AES-128-GCM (ESP32 hardware AES) | 89 µs | 13.9 ms | ~0.6 % |

- Software ChaCha20-Poly1305 is **2.3–2.4× faster** than hardware AES-128-GCM (64 B and 1024 B), because on the classic ESP32 only the AES block is accelerated and GHASH runs in software.
- 1200 MQTT messages, **0 lost**. Encryption adds less than 1 % to the round-trip even at 1024 B.


### Energy (simulated)

No INA219/INA226 current sensor was available, so with the instructor's approval the energy phase was done **in simulation** ([`simulation/`](simulation/README.md)): a datasheet current model of the ESP32, driven by the encryption times measured on the board, read by a virtual INA219 configured exactly like the firmware.

| 64-byte message, 54 Mbps (simulated) | Energy above idle | Overhead vs plain |
|---|---:|---:|
| Plain | 55.7 µJ | — |
| ChaCha20-Poly1305 | 61.3 µJ | **+5.6 µJ (+10 %)** |
| AES-128-GCM (HW) | 66.0 µJ | +10.3 µJ (+18.5 %) |

- Staying connected costs ~540 mW, so encryption adds only **~0.01 %** of the total energy per message (0.42 mAh per million messages).
- At 54 Mbps the overhead is mostly CPU time; at 1 Mbps it is mostly the 28 extra bytes on air.
- The simulation also shows that an INA219 at 10 msg/s could not resolve the per-message overhead: a PPK2/Joulescope would be needed.

![Energy per message (simulated)](results/simulation/plots/sim_energy_per_message.png)
![What the INA219 would see (simulated)](results/simulation/plots/sim_current_trace.png)

Full tables: [`results/summary.md`](results/summary.md) · [`results/simulation/summary.md`](results/simulation/summary.md) · Analysis: [`docs/analysis.md`](docs/analysis.md)

| Encryption time vs payload size | MQTT round-trip time |
|---|---|
| ![crypto](results/plots/crypto_time_vs_size.png) | ![rtt](results/plots/mqtt_rtt.png) |
| **CPU cycles per byte** | **Crypto share of the round trip** |
| ![cpb](results/plots/crypto_cycles_per_byte.png) | ![share](results/plots/mqtt_crypto_share.png) |

Raw logs: [`results/raw/`](results/raw/). Summary tables:
[`crypto_summary.csv`](results/crypto_summary.csv),
[`mqtt_summary.csv`](results/mqtt_summary.csv). Simulated energy:
[`results/simulation/`](results/simulation/).

## Hardware

| Part | Qty |
|---|---|
| ESP32 DevKit, 30 pin (tested: ESP32-D0WD-V3, CH340, USB-C) | 1 |
| INA219 (or INA226) current sensor, 0.1 ohm shunt - *planned for Phase 3, not available; energy was simulated* | (1) |
| MB102 breadboard power module + 9 V adapter - *planned for Phase 3* | (1) |
| Breadboard, USB-A to USB-C data cable, jumper wires (2 male-male, 5 male-female) | - |
| 3D-printed enclosure | 1 |

Full list: [hardware/BOM.md](hardware/BOM.md)

![Wiring](hardware/wiring/wiring_diagram.png)

**Setup A** (Phases 1-2, used for all measurements): ESP32 on USB.
**Setup B** (Phase 3, prepared but not built because the INA219 was not
available): the board is powered *through* the INA219 shunt from a 5 V supply
(MB102 module on the breadboard), USB unplugged, results sent over MQTT. The
firmware and wiring are ready; without a sensor the firmware prints
`ENERGY_SKIP`, and the energy phase is reproduced in simulation
(`py simulation/energy_sim.py`). Details: [docs/setup.md](docs/setup.md).

![Breadboard wiring with MB102](hardware/wiring/wiring_breadboard_mb102.png)

### 3D-printed enclosure

A parametric OpenSCAD case (base + lid) holds both boards, routes the wires
under the PCBs and leaves the USB port and the sensor terminal accessible.
Parametric source and print instructions: [hardware/enclosure/](hardware/enclosure/).


## Photos and video

| | |
|---|---|
| ![Bench overview](docs/images/1_bench_overview.jpg) | ![ESP32 board](docs/images/2_esp32_board.jpg) |
| **Test bench** | **ESP32-D0WD-V3 board (CH340, USB-C)** |
| ![Serial output](docs/images/3_serial_output.png) | ![Decrypt monitor](docs/images/4_decrypt_monitor.png) |
| **Serial log during a run** | **Live decryption on the PC (`tools/decrypt_monitor.py`)** |

Demo video: https://drive.google.com/drive/folders/1QGtzFq4YXzsOW2W7cXnRzpO4Gp-kYJbD?usp=drive_link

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
python tools/serial_logger.py --port COM4           # your port: pio device list
python analysis/analyze.py                          # -> results/summary.md + plots
python simulation/energy_sim.py                     # -> results/simulation/ (energy, simulated)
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
├── simulation/energy_sim.py     energy phase in simulation (virtual INA219)
├── results/                     raw logs, summary tables, plots, simulation/ (simulated energy)
├── hardware/                    BOM, wiring diagrams, 3D enclosure (OpenSCAD)
└── docs/                        proposal, analysis, setup guide, photos, broker config
```

## Limitations

* Energy is **simulated, not measured**: datasheet currents plus several
  assumptions (board overhead, stack time, noise), driven by the measured
  encryption times. Absolute values may be off by tens of percent; see
  [simulation/README.md](simulation/README.md).
* The simulation shows that the planned INA219 (~4 ms averaging) could measure
  the CPU loops but not the per-message overhead at 10 msg/s; a real
  measurement needs a PPK2 / Joulescope or a much higher message rate.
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
* Espressif, ESP32 Datasheet (power consumption by power modes, used by the energy simulation), https://www.espressif.com/en/support/documents/technical-documents
* Eclipse Mosquitto, https://mosquitto.org

## License

MIT - see [LICENSE](LICENSE).
