# Energy phase — SIMULATION results

> **Simulated, not measured.** The INA219 current sensor was not available. These numbers come from `simulation/energy_sim.py`: a datasheet current model of the ESP32 driven by the encryption times measured on the real board, the firmware's Phase-3 schedule, and a virtual INA219. Seed 2026. Model and assumptions: `simulation/README.md`.

Simulated idle (Wi-Fi + MQTT connected, Wi-Fi sleep off): **109.0 mA, 540 mW** at the 5 V input.

## Key findings

1. Staying connected costs 540 mW. At 10 messages/s that is 54 mJ of idle energy per message, while ChaCha20-Poly1305 adds only 5.6 µJ per 64 B message (**0.010 % of the total**).
2. Counting only the active energy above idle, encryption adds +10 % (64 B, ChaCha20-Poly1305) and is dominated by the CPU at 54 Mbps, but by the extra bytes on air at 1 Mbps.
3. The virtual INA219 reproduces CPU-loop energy within ~1 %, but for MQTT at 10 msg/s the window-to-window drift gives up to ±87 µJ/message — larger than the encryption overhead itself. The planned INA219 method could not have resolved the per-message overhead; a higher message rate or a PPK2/Joulescope is needed.

## Energy per message above idle (expected value, 802.11g 54 Mbps)

| Payload | Mode | Encryption CPU | MQTT stack CPU | Radio TX | Total | Overhead vs plain |
|---|---|---:|---:|---:|---:|---:|
| 64 B | plain | 0.0 µJ | 33.0 µJ | 22.8 µJ | **55.7 µJ** | — |
| 1024 B | plain | 0.0 µJ | 33.0 µJ | 89.3 µJ | **122.2 µJ** | — |
| 64 B | chacha20-poly1305 | 3.7 µJ | 33.0 µJ | 24.7 µJ | **61.3 µJ** | +5.6 µJ (+10.0 %) |
| 1024 B | chacha20-poly1305 | 29.8 µJ | 33.0 µJ | 93.1 µJ | **155.9 µJ** | +33.6 µJ (+27.5 %) |
| 64 B | aes128-gcm | 8.4 µJ | 33.0 µJ | 24.7 µJ | **66.0 µJ** | +10.3 µJ (+18.5 %) |
| 1024 B | aes128-gcm | 70.9 µJ | 33.0 µJ | 93.1 µJ | **196.9 µJ** | +74.7 µJ (+61.1 %) |

## Where does the encryption overhead come from? (H3)

| PHY rate | Mode, 64 B | Overhead vs plain | Share caused by CPU (encryption) | Share caused by extra bytes on air |
|---|---|---:|---:|---:|
| 802.11g 54 Mbps | chacha20-poly1305 | +5.6 µJ (+10.0 %) | 66 % | 34 % |
| 802.11g 54 Mbps | aes128-gcm | +10.3 µJ (+18.5 %) | 82 % | 18 % |
| 802.11b 1 Mbps | chacha20-poly1305 | +167.2 µJ (+14.3 %) | 2 % | 98 % |
| 802.11b 1 Mbps | aes128-gcm | +171.9 µJ (+14.7 %) | 5 % | 95 % |

## Virtual INA219 vs. true energy (can the planned method see it?)

| Test | Mode | Size | Virtual INA219: µJ/op above idle (mean ± sd, 3 repeats) | True µJ/op (model) | Error of mean |
|---|---|---:|---:|---:|---:|
| cpu | plain | 64 B | 0.09 ± 0.00 | 0.09 | -0.3 % |
| cpu | plain | 1024 B | 0.09 ± 0.00 | 0.09 | -0.8 % |
| cpu | chacha20 | 64 B | 1.26 ± 0.01 | 1.27 | -1.2 % |
| cpu | chacha20 | 1024 B | 17.59 ± 0.07 | 17.77 | -1.0 % |
| cpu | chacha20-poly1305 | 64 B | 3.76 ± 0.02 | 3.78 | -0.7 % |
| cpu | chacha20-poly1305 | 1024 B | 29.54 ± 0.11 | 29.93 | -1.3 % |
| cpu | aes128-gcm | 64 B | 8.37 ± 0.06 | 8.49 | -1.4 % |
| cpu | aes128-gcm | 1024 B | 70.25 ± 0.03 | 70.95 | -1.0 % |
| mqtt | plain | 64 B | 71.44 ± 87.35 | 55.60 | +28.5 % |
| mqtt | plain | 1024 B | 142.25 ± 20.51 | 122.80 | +15.8 % |
| mqtt | chacha20-poly1305 | 64 B | 132.79 ± 51.18 | 61.18 | +117.1 % |
| mqtt | chacha20-poly1305 | 1024 B | 131.89 ± 72.32 | 155.25 | -15.0 % |
| mqtt | aes128-gcm | 64 B | 143.59 ± 67.37 | 66.12 | +117.2 % |
| mqtt | aes128-gcm | 1024 B | 197.63 ± 65.49 | 195.97 | +0.8 % |

Battery reference (as in analyze.py): 2000 mAh @ 3.7 V. 1 µJ per message × 1 million messages = 1 J = 0.075 mAh.

- chacha20-poly1305, 64 B: +5.6 µJ/message → **0.42 mAh extra per 1 million messages** (0.021 % of a 2000 mAh battery).
- aes128-gcm, 64 B: +10.3 µJ/message → **0.77 mAh extra per 1 million messages** (0.039 % of a 2000 mAh battery).

Inputs (seal, median cycles @ 240 MHz, measured on the board): chacha20 3002/45047, chacha20-poly1305 9401/76048, aes128-ctr 5220/55260, aes128-gcm 21396/180573 (64 B / 1024 B).

