# Photos

Photos and screenshots of the real test bench (own photos, no stock images).
The main README links to exactly these names:

| File | What it shows |
|---|---|
| `1_bench_overview.jpg` | The whole setup: laptop with Mosquitto, ESP32 on USB |
| `2_esp32_board.jpg` | Close-up of the ESP32-D0WD-V3 board (CH340, USB-C) |
| `3_serial_output.png` | Screenshot of the serial log during a benchmark run |
| `4_decrypt_monitor.png` | Screenshot of `tools/decrypt_monitor.py` (ciphertext vs. plaintext) |

The energy setup (INA219 + MB102) was not built because the sensor was not
available; its wiring is documented in `hardware/wiring/` and the energy phase
was done in simulation (`simulation/`).
