# Test-bench enclosure

A small two-part case (base + lid) that holds the ESP32 DevKit V1 and the
INA219/INA226 module side by side during the measurements, keeps the wiring
tidy and stops the boards from sliding around on the desk.

| File | What it is |
|---|---|
| `bench_enclosure.scad` | Parametric source (OpenSCAD). All sizes are variables at the top. |

## How it holds the boards

* Each board rests on two **ledges at its short ends**. These ends have no
  pins on the DevKit, so the header pins hang freely into the pocket below.
* **Slots under the PCB** in the long walls let the Dupont wires leave
  sideways; above the PCB the walls stay closed so the boards cannot slide.
  Plug the wires onto the pins first, thread them out, then drop the board in.
* A **passage in the divider** carries SDA, SCL, 3V3, GND and VIN straight
  from the ESP32 to the sensor.
* The **USB opening** at the left end is used for Setup A (USB power).
* The lid has a rim that locates it in the ESP32 bay, vent slots, and a window
  for the sensor's screw terminal.

## Export and print

1. Measure both PCBs with a caliper (length, width) and update
   `esp_l`, `esp_w`, `ina_l`, `ina_w`. Boards from different sellers differ by
   1-3 mm.
2. Install [OpenSCAD](https://openscad.org) (free), open the file.
3. Set `part = "base"`, render (F6), *File > Export > Export as STL*.
   Repeat with `part = "lid"`.
4. Print in PLA, 0.2 mm layers, 20 % infill, no supports
   (base upright, lid with the rim pointing up).

Default outer size: about 85 x 33 x 40 mm.
