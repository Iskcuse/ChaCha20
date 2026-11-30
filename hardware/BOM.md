# Bill of materials

| # | Part | Qty | Used for | Notes |
|---|---|---|---|---|
| 1 | ESP32 DevKit V1 (ESP32-WROOM-32, 30 pin) | 1 | Device under test | Any classic ESP32 board works; pin names in the diagram are for DevKit V1. Tested with: ESP32-D0WD-V3 (rev 3), CH340 USB-serial chip, USB-C |
| 2 | INA219 current sensor breakout (or INA226) | 1 | Energy measurement (Phase 3) - planned; not available, so Phase 3 was simulated (`simulation/`) | Check the shunt marking: `R100` = 0.1 ohm (default in `config.h`) |
| 3 | USB data cable (micro-USB or USB-C, to match the board) | 1 | Flashing, serial log, Setup A power | Must carry data, not only charge |
| 4 | Jumper wires, male-female and male-male | ~10 | Wiring | Female ends plug directly onto the board pins |
| 5 | Breadboard (optional) | 1 | Prototyping | Not needed when the enclosure is used |
| 6 | 5 V supply: MB102 breadboard power module + 9 V adapter (or a 5 V bench supply) | 1 | Setup B power, through the sensor | Alternative: phone charger + spare USB cable, see `docs/setup.md` |
| 6a | USB current/voltage tester (USB-C) | 1 | Fallback for Phase 3 without INA219 | Reads only an average on a display: long windows, values recorded by hand |
| 7 | Laptop with Wi-Fi | 1 | MQTT broker (Mosquitto), logging, analysis | Must be on the same 2.4 GHz network as the ESP32 |
| 8 | 3D-printed enclosure (base + lid) | 1 | Holds boards and wiring | `hardware/enclosure/`, about 15 g PLA |

The parts actually used for the measurements are 1, 3, 7 (Setup A). Parts 2, 5,
6 and 6a are for the real energy setup (Setup B), which is fully prepared in
firmware and wiring.

Software (all free): PlatformIO (VS Code extension or CLion plugin),
Mosquitto MQTT broker, Python 3.10+, OpenSCAD.
