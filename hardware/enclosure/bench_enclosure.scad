// ===========================================================================
//  ESP32 ChaCha20 Benchmark - test-bench enclosure (base + lid)
//
//  Holds an ESP32 DevKit V1 and an INA219/INA226 breakout side by side.
//  The boards rest on small ledges at their short ends, header pins pointing
//  DOWN into a pocket; jumper wires leave through side slots under the PCB.
//  Assembly: plug the wires onto the pins, thread them out through the slots,
//  then drop the board onto its ledges.
//  A passage in the divider lets the 4 sensor wires go straight across.
//
//  1. MEASURE your boards with a caliper and edit the values below
//  2. OpenSCAD: set part = "base", press F6, File > Export > STL
//               set part = "lid",  press F6, export again
//  3. Print: base upright, lid flat (rim up). PLA, 0.2 mm layers, no supports.
// ===========================================================================

/* [Render] */
part = "both";          // [both, base, lid]

/* [Boards - MEASURE YOURS] */
esp_l = 51.5;           // ESP32 DevKit V1 (30 pin) PCB length, mm
esp_w = 28.5;           // PCB width, mm
ina_l = 25.5;           // INA219 / INA226 module length, mm
ina_w = 22.5;           // module width, mm
pcb_t = 1.6;            // PCB thickness

/* [Space around the boards] */
clr   = 0.4;            // fit clearance per side
below = 22;             // room under the PCB for header pins + Dupont plugs
above = 14;             // room over the PCB (module, USB, screw terminal)

/* [Shell] */
wall    = 2;
floor_t = 2;
ledge   = 2.5;          // how far the support ledges reach under the PCB ends
lid_t   = 2;
corner  = 3;            // outer corner radius
usb_w   = 12;           // opening for the micro-USB / USB-C plug
usb_h   = 9;

$fn = 32;

// ---------------- derived sizes ----------------
esp_bl = esp_l + 2 * clr;               // bay length / width incl. clearance
esp_bw = esp_w + 2 * clr;
ina_bl = ina_l + 2 * clr;
ina_bw = ina_w + 2 * clr;
bay_w  = max(esp_bw, ina_bw);

L = wall + esp_bl + wall + ina_bl + wall;
W = wall + bay_w + wall;
H = floor_t + below + pcb_t + above;
pcb_z = floor_t + below;                // underside of both PCBs

esp_x0 = wall;
ina_x0 = wall + esp_bl + wall;

// ---------------- helpers ----------------
module rounded_box(size, r) {
    hull()
        for (x = [r, size[0] - r], y = [r, size[1] - r])
            translate([x, y, 0]) cylinder(r = r, h = size[2]);
}

// Volume removed for one board: the pocket minus two support ledges.
module bay(x0, bl, bw) {
    y0 = (W - bw) / 2;
    difference() {
        translate([x0, y0, floor_t]) cube([bl, bw, H]);
        translate([x0 - 1, y0 - 1, 0]) cube([ledge + 1, bw + 2, pcb_z]);
        translate([x0 + bl - ledge, y0 - 1, 0]) cube([ledge + 1, bw + 2, pcb_z]);
    }
}

// Slots in both long walls, BELOW the PCB, for the Dupont wires.
// The walls stay closed above the PCB so the boards cannot slide sideways.
slot_z = floor_t + 4;
slot_h = pcb_z - 1 - slot_z;
module wire_slots(x0, bl, bw) {
    y0 = (W - bw) / 2;
    sl = bl - 2 * ledge - 4;
    translate([x0 + ledge + 2, -1, slot_z]) cube([sl, y0 + 1.01, slot_h]);
    translate([x0 + ledge + 2, W - y0 - 0.01, slot_z]) cube([sl, y0 + 1.01, slot_h]);
}

// ---------------- parts ----------------
module base() {
    difference() {
        rounded_box([L, W, H], corner);

        bay(esp_x0, esp_bl, esp_bw);
        bay(ina_x0, ina_bl, ina_bw);

        wire_slots(esp_x0, esp_bl, esp_bw);
        wire_slots(ina_x0, ina_bl, ina_bw);

        // passage through the divider for SDA / SCL / 3V3 / GND / VIN
        translate([ina_x0 - wall - 1, W / 2 - 7, slot_z]) cube([wall + 2, 14, slot_h]);

        // USB plug opening - put the DevKit in with its USB port facing x = 0
        translate([-1, W / 2 - usb_w / 2, pcb_z - 1]) cube([wall + 2, usb_w, usb_h]);
    }
}

module lid() {
    rim_gap = 0.3;
    difference() {
        union() {
            rounded_box([L, W, lid_t], corner);
            // locating rim that drops into the ESP32 bay
            translate([esp_x0 + rim_gap, (W - esp_bw) / 2 + rim_gap, lid_t - 0.01])
                difference() {
                    cube([esp_bl - 2 * rim_gap, esp_bw - 2 * rim_gap, 3]);
                    translate([1.2, 1.2, -1])
                        cube([esp_bl - 2 * rim_gap - 2.4, esp_bw - 2 * rim_gap - 2.4, 5]);
                }
        }
        // ventilation slots over the ESP32
        for (i = [0 : 4])
            translate([esp_x0 + 8 + i * 8, W / 2 - 8, -1]) cube([3, 16, lid_t + 2]);

        // window over the sensor: access to the VIN+ / VIN- screw terminal
        translate([ina_x0 + 1, (W - ina_bw) / 2 + 1, -1]) cube([ina_bl - 2, ina_bw - 2, lid_t + 2]);

        // label on the outer face (mirrored, so it reads correctly once flipped)
        translate([esp_x0 + esp_bl / 2, W - 2, -0.01])
            mirror([0, 1, 0])
                linear_extrude(0.61)
                    text("ChaCha20 bench", size = 3.2, halign = "center");
    }
}

// ---------------- output ----------------
if (part == "base") base();
if (part == "lid")  lid();
if (part == "both") {
    base();
    translate([0, W + 10, 0]) lid();
}

echo(str("Outer size: ", L, " x ", W, " x ", H, " mm"));
