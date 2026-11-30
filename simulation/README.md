# Energy phase in simulation (virtual INA219)

The real energy measurement (Phase 3) needs an INA219/INA226 current sensor. The sensor was not available, so with the instructor's approval Phase 3 is done **in simulation**. Everything in `results/simulation/` is **simulated, not measured**.

## What is simulated

```
measured on the real ESP32                datasheet current model              virtual INA219
(Phase 1: cycles of seal())   ──►  current of the board every 5 µs   ──►  0.1 Ω shunt, 12-bit ADC,
                                   (idle / CPU busy / Wi-Fi TX)            8-sample avg (4.26 ms),
firmware Phase-3 schedule      ──►  10 s windows, 3 repeats            ──►  read every 2 ms, E += V·I·dt
(config.h)                                                                 (same as energy_bench.cpp)
```

The simulation does **not** invent encryption times: it uses the median clock cycles measured on the board (`results/raw/serial_20261121_124644.csv`). Only the electrical side (current, sensor) is modelled.

## Current model

| Parameter | Value | Source |
|---|---|---|
| Wi-Fi receive / listening (Wi-Fi sleep off) | 97 mA | ESP32 datasheet: RX 802.11b/g/n 95–100 mA |
| One busy CPU core at 240 MHz | +19 mA | datasheet modem-sleep 240 MHz: 30–68 mA → (68−30)/2 |
| Wi-Fi TX 802.11g 54 Mbps | 190 mA | datasheet: 190 mA @ +16 dBm |
| Wi-Fi TX 802.11b 1 Mbps | 240 mA | datasheet: 240 mA @ +19.5 dBm |
| Board overhead (LDO, CH340, LED) | 12 mA | assumption |
| Supply | 5.00 V MB102, 0.3 Ω source + 0.1 Ω shunt | assumption |
| MQTT/TCP/IP stack CPU time per publish | 350 µs | assumption |
| MAC retransmissions | 3 % | assumption |
| Wi-Fi housekeeping TX bursts | 3 /s × 60 µs | assumption |
| Drift between windows / fast noise | 0.08 mA / 0.4 mA rms | assumption |

Airtime of a frame: payload + nonce/tag + MQTT (topic of equal length for all modes) + TCP/IP + 802.11 headers; OFDM 54 Mbps = 20 µs preamble + 4 µs symbols, 802.11b 1 Mbps = 192 µs preamble + 8 µs/byte.

## Virtual INA219

Configuration `0x19DF` as in `power_monitor.cpp`: shunt ADC 12-bit, 8 samples averaged (8 × 532 µs = 4.26 ms), shunt LSB 10 µV (0.1 mA with 0.1 Ω), bus LSB 4 mV, ~1 LSB noise per conversion. The firmware reads the registers every 2 ms and integrates `E += V·I·dt`. For every window the script also computes the exact ("true") workload energy, so the error of the measurement method itself is visible.

## Run

```
py simulation\energy_sim.py
```
Deterministic (seed 2026), takes a few seconds. Options: `--seed N`, `--out DIR`, `--from-log [files]` (read cycle counts from Phase-1 logs instead of the built-in table), `--no-plots`.

## Output

| File | Content |
|---|---|
| `results/simulation/summary.md` | key findings and tables |
| `results/simulation/sim_energy_raw.csv` | ENERGY rows in the firmware log format (`META,simulated,1`) |
| `results/simulation/sim_energy_summary.csv` | virtual INA219 vs true energy per test |
| `results/simulation/sim_message_breakdown.csv` | per-message energy split: stack CPU / encryption CPU / radio, at 54 and 1 Mbps |
| `results/simulation/plots/sim_current_trace.png` | true current vs what the INA219 sees |
| `results/simulation/plots/sim_energy_per_message.png` | energy per MQTT message |
| `results/simulation/plots/sim_energy_cpu_per_op.png` | CPU-loop energy per encryption |
| `results/simulation/plots/sim_overhead_cpu_vs_air.png` | H3: CPU vs extra bytes on air |

## Limitations

- Current values are datasheet values for the chip, not for this particular board; board overhead, stack time and noise are assumptions. Absolute numbers can be off by tens of percent; the comparison between modes is more reliable than the absolute values.
- The model assumes the CPU draws the same current for every cipher (the AES accelerator's own current is not modelled).
- No sleep modes: Wi-Fi stays on (`WiFi.setSleep(false)`), as in the firmware.
- The only way to replace this with real data is to connect an INA219/INA226: the firmware already supports it with no code changes.
