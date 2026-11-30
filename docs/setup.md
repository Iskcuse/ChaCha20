# Setup and replication guide

Follow these steps to reproduce every number in this repository.
Time needed: about 1 hour for the first setup, about 15 minutes per full run.

---

## 1. Install the software

| Tool | Why | Get it |
|---|---|---|
| **PlatformIO** | builds and flashes the firmware | VS Code + *PlatformIO IDE* extension, **or** CLion + *PlatformIO* plugin |
| **Mosquitto** | MQTT broker on your laptop | https://mosquitto.org/download |
| **Python 3.10+** | logging and analysis scripts | https://python.org |
| **OpenSCAD** (optional) | edit/export the enclosure | https://openscad.org |

```bash
git clone https://github.com/<your-user>/esp32-chacha20-mqtt-benchmark.git
cd esp32-chacha20-mqtt-benchmark
pip install -r tools/requirements.txt
```

> **Windows notes (tested on Windows with CLion):**
> - If `python` only prints `Python` or opens the Microsoft Store, use the
>   launcher `py` instead (`py -m pip ...`, `py tools/serial_logger.py ...`).
> - If the IDE plugin does not put `pio` on the PATH, install PlatformIO Core
>   with pip and define a shortcut in every new PowerShell terminal:
>   ```powershell
>   py -m pip install -U platformio
>   function pio { py -m platformio @args }
>   ```

**IDE:** open the `firmware/` folder (the one containing `platformio.ini`)
as the project. In VS Code use *PlatformIO: Open Project*. In CLion install
the PlatformIO plugin and open `firmware/`.

## 2. Start the MQTT broker

```bash
mosquitto -c docs/mosquitto.conf -v
```

Find your laptop's IP address on the Wi-Fi network:
Windows `ipconfig`, macOS `ipconfig getifaddr en0`, Linux `hostname -I`.

> **Windows:**
> - Install: `winget install -e --id EclipseFoundation.Mosquitto`, then run it
>   with the full path:
>   `& "C:\Program Files\mosquitto\mosquitto.exe" -c docs\mosquitto.conf -v`
> - The installer also starts a Mosquitto *service* that listens on
>   localhost only. Stop it (admin PowerShell): `net stop mosquitto`.
> - Open port 1883 in the firewall (admin PowerShell, once). Phone hotspots
>   are usually classified as *public* networks, so allow all profiles:
>   ```powershell
>   New-NetFirewallRule -DisplayName "Mosquitto 1883" -Direction Inbound -Protocol TCP -LocalPort 1883 -Action Allow -Profile Any
>   ```
> - Check that the broker listens on all interfaces:
>   `netstat -an | findstr 1883` must show `0.0.0.0:1883 ... LISTENING`.
> - The laptop gets a **new IP address on every network**. Run `ipconfig`
>   again after switching Wi-Fi and update `secrets.h` (then re-flash).
>
> **University Wi-Fi** often blocks device-to-device traffic. Use a phone
> hotspot (2.4 GHz) for both the laptop and the ESP32.

Quick test from a second terminal:
```bash
mosquitto_sub -h localhost -t 'bench/#' -v
```

## 3. Configure the firmware

```bash
cp firmware/include/secrets.example.h firmware/include/secrets.h
python tools/make_keys.py      # prints fresh keys
```

Edit `firmware/include/secrets.h`: Wi-Fi name and password, broker IP from
step 2, and paste the generated keys. `secrets.h` is git-ignored.

All benchmark settings (payload sizes, number of messages, which phases run,
pins, shunt value) are in `firmware/include/config.h`.

## 4. Verify the crypto code (optional, no board needed)

```bash
cd firmware
pio test -e native        # needs gcc/clang on the PC (on Windows: MinGW-w64)
pio test -e esp32dev      # or run the same tests on the board itself
```
Expected: 9 tests, 0 failures (RFC 8439 vectors + random vectors from
pyca/cryptography). The firmware also runs a self-test at every boot.

## 5. Setup A - crypto and latency (Phase 1 + 2)

Connect the ESP32 to the laptop with the USB cable. Nothing else is needed.

```bash
cd firmware
pio run -e esp32dev -t upload           # build + flash
cd ..
python tools/serial_logger.py --port COM4   # your port: COMx / /dev/ttyUSB0 / /dev/cu.usbserial-*
```
`pio device list` shows the port. Opening the port usually resets the board,
so the run is captured from `BEGIN`; if the output starts in the middle,
press **EN** (reset). Phase 1 takes about 1 minute, Phase 1 + 2 about
3-4 minutes. The logger stops when the firmware prints `DONE` and saves the file to
`results/raw/serial_<date>.csv`.

Optional, for the video: in another terminal run
```bash
python tools/decrypt_monitor.py --chacha-key <hex> --aes-key <hex>
```
It shows each message as the broker sees it (ciphertext) and after decryption.

## 6. Setup B - energy (Phase 3)

![wiring](../hardware/wiring/wiring_diagram.png)

| From | To | Wire |
|---|---|---|
| Power supply **+5 V** | INA219 **VIN+** | red |
| INA219 **VIN-** | ESP32 **VIN** | red |
| Power supply **GND** | ESP32 **GND** | black |
| INA219 **GND** | ESP32 **GND** | black |
| INA219 **VCC** | ESP32 **3V3** | orange |
| INA219 **SDA** | ESP32 **D21** | blue |
| INA219 **SCL** | ESP32 **D22** | yellow |

1. Flash the firmware first (Setup A), then **unplug the USB cable**.
2. Set the bench supply to **5.0 V, current limit 0.5 A**, then connect it.
3. Start the MQTT logger on the laptop:
   ```bash
   python tools/mqtt_logger.py --host localhost
   ```
4. Press **EN** on the ESP32. Phases 1-3 run again (about 8 minutes); all
   result rows arrive over MQTT and the logger saves them to
   `results/raw/mqtt_<date>.csv`.
5. Do not touch the board or wires while it measures.

**Never** connect USB and the bench supply at the same time: the board would
draw part of its current from USB, past the sensor.

### No bench supply? Option with a spare USB cable

Cut a spare USB cable (laptop side stays a normal USB plug). Inside are
4 wires: red (+5 V), black (GND), green and white (data). Join everything back
**except the red wire**: connect the red wire coming from the laptop to
**VIN+** and the red wire going to the ESP32 to **VIN-**. Now all the board's
current flows through the shunt and the serial port still works, so
`serial_logger.py` can be used. The measured current then also includes the
USB-serial chip on the board (a constant offset that cancels out in the
"above idle" numbers).

### Energy phase without a sensor (simulation)

The INA219 was not available for this project, so Phase 3 was reproduced in
simulation. Without a sensor the firmware prints `ENERGY_SKIP` and continues.
The simulation uses the clock cycles measured in Phase 1, a datasheet current
model of the ESP32 and a virtual INA219 configured like `power_monitor.cpp`:

```bash
py simulation\energy_sim.py
```
Deterministic (seed 2026), needs numpy + matplotlib, writes
`results/simulation/` (summary, CSV tables, plots). All its numbers are
**simulated, not measured**; model and assumptions: `simulation/README.md`.

## 7. Analyse

```bash
python analysis/analyze.py
```
Reads every file in `results/raw/` and writes `results/summary.md`, the CSV
summary tables (`energy_summary.csv` only if the logs contain ENERGY rows from
a real sensor) and the plots in `results/plots/`.

## Troubleshooting

| Symptom | Fix |
|---|---|
| `Missing include/secrets.h` | step 3 |
| `NET,wifi_failed` | 2.4 GHz network? Correct password? Try a phone hotspot |
| `NET,mqtt_connect_failed,host=...,state=-2` | TCP connection failed. Compare `host=` with `ipconfig` (laptop IP changes with the network), check `netstat -an \| findstr 1883`, firewall rule (section 2) |
| `pio` / `python` not recognised (Windows) | see the Windows notes in section 1 |
| Upload fails / no port | data cable? Hold **BOOT** while the upload starts; install the CP210x or CH340 USB driver |
| `ENERGY_SKIP,no_current_sensor_found_at_0x40` | check SDA/SCL/VCC/GND; address jumpers on the module |
| Current reads ~0 mA | board is still powered over USB, or VIN+/VIN- are swapped |
| Negative current | VIN+ and VIN- swapped |
| Many `lost` messages | weak Wi-Fi: move closer to the router, check `META,wifi_rssi_dbm` |
