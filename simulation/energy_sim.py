#!/usr/bin/env python3
"""
energy_sim.py - Phase 3 (energy) of the ESP32 ChaCha20 benchmark, in simulation.

Why: the INA219/INA226 current sensor needed for the real energy phase was not
available. This script replaces the missing hardware with a simulation of the
whole measurement chain:

  1. a current model of the ESP32 dev board (datasheet values, see simulation/README.md),
     driven by the REAL encryption times measured on the board (Phase 1);
  2. the exact Phase-3 test schedule of the firmware (idle / CPU loop / MQTT 10 msg/s,
     10 s windows, 3 repeats, final idle);
  3. a virtual INA219 (0.1 ohm shunt, 12-bit, 8-sample averaging = 4.26 ms,
     10 uV shunt LSB, 4 mV bus LSB, noise) read every 2 ms like power_monitor.cpp;
  4. the same energy integration as energy_bench.cpp: E += V * I * dt.

Every window is computed twice: "true" energy (exact integral of the model, 5 us
resolution) and "measured" energy (what the virtual INA219 + firmware would report).
That shows both the expected result AND whether the planned method could resolve it.

Output (default results/simulation/):
  sim_energy_raw.csv        ENERGY rows in the firmware log format (+ META simulated,1)
  sim_energy_summary.csv    per test/cipher/size: measured mean +- sd, true value, error
  sim_message_breakdown.csv per-message energy split: MQTT stack CPU, encryption CPU, radio
  summary.md                human-readable tables
  plots/*.png               4 figures

Usage:  py simulation/energy_sim.py               (deterministic, seed 2026)
        py simulation/energy_sim.py --from-log results/raw/serial_20261121_124644.csv
Requires numpy + matplotlib (already needed by analysis/analyze.py).

ALL RESULTS OF THIS SCRIPT ARE SIMULATED, NOT MEASURED.
"""
import argparse
import csv
import glob
import math
import os
import statistics
import sys

import numpy as np

# --------------------------------------------------------------------------
# 1. Inputs measured on the real ESP32 (Phase 1, results/raw/serial_20261121_124644.csv)
#    median clock cycles of seal() at 240 MHz
# --------------------------------------------------------------------------
CPU_MHZ = 240.0
MEASURED_SEAL_CYCLES = {
    # cipher:            {size: cycles}
    "plain":             {64: 0, 1024: 0},          # no crypto work (modelled as zero)
    "chacha20":          {64: 3002, 1024: 45047},
    "chacha20-poly1305": {64: 9401, 1024: 76048},
    "aes128-ctr":        {64: 5220, 1024: 55260},
    "aes128-gcm":        {64: 21396, 1024: 180573},
}
OVERHEAD_BYTES = {"plain": 0, "chacha20": 12, "chacha20-poly1305": 28,
                  "aes128-ctr": 12, "aes128-gcm": 28}

# Firmware Phase-3 schedule (config.h)
ENERGY_WINDOW_S = 10.0
ENERGY_REPEATS = 3
MQTT_RATE_HZ = 10
CPU_CIPHERS = ["plain", "chacha20", "chacha20-poly1305", "aes128-gcm"]
MQTT_CIPHERS = ["plain", "chacha20-poly1305", "aes128-gcm"]
SIZES = [64, 1024]          # sizes with measured cycle counts
SAMPLE_PERIOD_S = 0.002     # POWER_SAMPLE_PERIOD_MS 2

# --------------------------------------------------------------------------
# 2. Current model (ESP32 datasheet, Espressif, "Power consumption by power modes")
# --------------------------------------------------------------------------
M = dict(
    v_source=5.00,          # MB102 breadboard supply, 5 V rail
    r_source=0.30,          # ohm, supply + wiring resistance
    r_shunt=0.10,           # ohm, INA219 "R100"
    i_board_mA=12.0,        # AMS1117 quiescent + CH340 + power LED (assumption)
    i_rx_listen_mA=97.0,    # datasheet: receive 802.11b/g/n 95-100 mA (WiFi.setSleep(false))
    di_cpu_mA=19.0,         # one busy core at 240 MHz: (68-30)/2 mA, datasheet modem-sleep 30-68 mA
    i_tx_54M_mA=190.0,      # datasheet: TX 802.11g OFDM 54 Mbps @16 dBm
    i_tx_1M_mA=240.0,       # datasheet: TX 802.11b DSSS 1 Mbps @19.5 dBm
    t_stack_us=350.0,       # CPU time of PubSubClient + lwIP + Wi-Fi driver per publish (assumption)
    t_loop_us=1.0,          # loop overhead per seal() call in the CPU test
    retx_prob=0.03,         # MAC retransmission probability
    hk_tx_rate_hz=3.0,      # Wi-Fi housekeeping TX (null frames, ARP, TCP ACK) per second
    hk_tx_us=60.0,
    drift_sd_mA=0.08,       # slow drift between windows (temperature, supply)
    noise_sd_mA=0.4,        # fast supply / regulator noise seen by the ADC (per 5 us step)
)
TOPIC_PREFIX = "bench/esp32/data/"
TOPIC_LEN = len(TOPIC_PREFIX) + 10   # topic length normalised for all modes (isolates the +28 B effect)
# per-frame overhead bytes: MQTT fixed hdr 2 + topic len 2 + TCP 20 + IP 20 + LLC/SNAP 8 + MAC 24 + FCS 4
FRAME_OVERHEAD = 2 + 2 + 20 + 20 + 8 + 24 + 4

# Virtual INA219 (config 0x19DF in power_monitor.cpp)
INA_CONV_US = 532.0          # 12-bit conversion
INA_AVG = 8                  # 8-sample average -> 4.256 ms
INA_I_LSB_mA = 0.010 / 0.1   # 10 uV / 0.1 ohm = 0.1 mA
INA_V_LSB = 0.004
INA_CONV_NOISE_mA = 0.10     # ~1 LSB rms per conversion

DT_US = 5.0                  # simulation time step

COLORS = {"plain": "#8a8986", "chacha20": "#2a78d6", "chacha20-poly1305": "#eb6834",
          "aes128-gcm": "#1baf7a", "aes128-ctr": "#eda100"}


def us_of(cipher, size, cycles_table):
    return cycles_table[cipher][size] / CPU_MHZ


def airtime_us(payload_bytes, cipher, phy="54M"):
    """802.11 airtime of one MQTT publish frame (DATA only, ACK is RX)."""
    topic = TOPIC_LEN   # same length for every mode, so only nonce+tag differ
    L = payload_bytes + OVERHEAD_BYTES[cipher] + topic + FRAME_OVERHEAD
    if phy == "54M":   # OFDM: 20 us preamble + 4 us symbols of 216 data bits
        return 20.0 + 4.0 * math.ceil((16 + 8 * L + 6) / 216.0)
    # 802.11b 1 Mbps, long preamble 192 us
    return 192.0 + 8.0 * L


# --------------------------------------------------------------------------
# 3. Window simulation
# --------------------------------------------------------------------------
class Window:
    def __init__(self, rng):
        self.n = int(ENERGY_WINDOW_S * 1e6 / DT_US)
        self.rng = rng
        drift = rng.normal(0.0, M["drift_sd_mA"])
        self.work_uJ = 0.0      # exact energy of the workload only (truth, no drift/noise)
        self.i = np.full(self.n, M["i_board_mA"] + M["i_rx_listen_mA"] + drift, dtype=np.float64)
        # Wi-Fi housekeeping bursts
        k = rng.poisson(M["hk_tx_rate_hz"] * ENERGY_WINDOW_S)
        for t in rng.uniform(0, ENERGY_WINDOW_S * 1e6, k):
            self.add(t, M["hk_tx_us"], M["i_tx_54M_mA"] - M["i_rx_listen_mA"], work=False)

    def add(self, t0_us, dur_us, d_mA, work=True):
        if work:
            v_nom = M["v_source"] - (M["i_board_mA"] + M["i_rx_listen_mA"]) * 1e-3 * (M["r_source"] + M["r_shunt"])
            self.work_uJ += v_nom * d_mA * dur_us * 1e-3
        a = int(t0_us / DT_US)
        b = int(math.ceil((t0_us + dur_us) / DT_US))
        a, b = max(a, 0), min(b, self.n)
        if b <= a:
            return
        # exact charge: spread fractional edges
        self.i[a:b] += d_mA
        frac_lo = (t0_us / DT_US) - a
        frac_hi = b - (t0_us + dur_us) / DT_US
        self.i[a] -= d_mA * frac_lo
        if b - 1 > a:
            self.i[b - 1] -= d_mA * frac_hi

    def finish(self):
        self.i += self.rng.normal(0.0, M["noise_sd_mA"], self.n)
        self.v = M["v_source"] - self.i * 1e-3 * (M["r_source"] + M["r_shunt"])  # at INA219 VIN-

    def true_energy_mJ(self):
        return float(np.sum(self.v * self.i) * DT_US * 1e-6)  # V * mA * s = mJ

    def ina219(self):
        """virtual INA219 read every 2 ms -> (I_mA[], V[])"""
        conv = int(INA_CONV_US / DT_US)
        block = conv * INA_AVG
        phase = int(self.rng.integers(0, block))
        nblocks = (self.n - phase) // block
        seg = self.i[phase:phase + nblocks * block].reshape(nblocks, INA_AVG, conv)
        conv_means = seg.mean(axis=2) + self.rng.normal(0, INA_CONV_NOISE_mA, (nblocks, INA_AVG))
        i_reg = np.round(conv_means.mean(axis=1) / INA_I_LSB_mA) * INA_I_LSB_mA
        vseg = self.v[phase:phase + nblocks * block].reshape(nblocks, INA_AVG * conv)
        v_reg = np.round(vseg[:, -conv:].mean(axis=1) / INA_V_LSB) * INA_V_LSB
        t_done = phase + (np.arange(nblocks) + 1) * block           # register update times (steps)
        step = int(SAMPLE_PERIOD_S * 1e6 / DT_US)
        t_read = np.arange(step, self.n + 1, step)
        idx = np.searchsorted(t_done, t_read, side="right") - 1
        ok = idx >= 0
        return i_reg[idx[ok]], v_reg[idx[ok]]


def measure(win):
    i_s, v_s = win.ina219()
    e = float(np.sum(v_s * i_s) * SAMPLE_PERIOD_S)   # firmware: E += V*I*dt (mJ)
    return dict(samples=len(i_s), avg_mA=float(i_s.mean()), min_mA=float(i_s.min()),
                max_mA=float(i_s.max()), avg_V=float(v_s.mean()),
                avg_mW=float((v_s * i_s).mean()), energy_mJ=e)


def idle_window(rng):
    w = Window(rng)
    w.finish()
    return w


def cpu_window(rng, cipher, size, cyc):
    w = Window(rng)
    t_op = us_of(cipher, size, cyc) + M["t_loop_us"]
    ops = int(ENERGY_WINDOW_S * 1e6 // t_op)
    w.add(0, ENERGY_WINDOW_S * 1e6, M["di_cpu_mA"])     # core 1 busy for the whole window
    w.finish()
    return w, ops


def mqtt_window(rng, cipher, size, cyc, phy="54M"):
    w = Window(rng)
    period = 1e6 / MQTT_RATE_HZ
    ops = int(ENERGY_WINDOW_S * MQTT_RATE_HZ)
    t_enc = us_of(cipher, size, cyc)
    i_tx = M["i_tx_54M_mA"] if phy == "54M" else M["i_tx_1M_mA"]
    air = airtime_us(size, cipher, phy)
    for k in range(ops):
        t = k * period + rng.uniform(0, 200)
        w.add(t, t_enc, M["di_cpu_mA"])                           # encryption
        w.add(t + t_enc, M["t_stack_us"], M["di_cpu_mA"])         # MQTT/TCP/IP stack
        tx0 = t + t_enc + M["t_stack_us"]
        w.add(tx0, air, i_tx - M["i_rx_listen_mA"])              # radio TX
        if rng.random() < M["retx_prob"]:
            w.add(tx0 + air + 100, air, i_tx - M["i_rx_listen_mA"])
    w.finish()
    return w, ops


# --------------------------------------------------------------------------
# 4. Analytic per-message breakdown (expected value, no noise)
# --------------------------------------------------------------------------
def breakdown(cipher, size, cyc, phy):
    v = M["v_source"] - (M["i_board_mA"] + M["i_rx_listen_mA"]) * 1e-3 * (M["r_source"] + M["r_shunt"])
    i_tx = M["i_tx_54M_mA"] if phy == "54M" else M["i_tx_1M_mA"]
    air = airtime_us(size, cipher, phy) * (1 + M["retx_prob"])
    e_enc = v * M["di_cpu_mA"] * us_of(cipher, size, cyc) * 1e-3       # uJ  (V*mA*us = nJ -> *1e-3 uJ)
    e_stack = v * M["di_cpu_mA"] * M["t_stack_us"] * 1e-3
    e_radio = v * (i_tx - M["i_rx_listen_mA"]) * air * 1e-3
    return dict(enc_uJ=e_enc, stack_uJ=e_stack, radio_uJ=e_radio, total_uJ=e_enc + e_stack + e_radio,
                airtime_us=air)


# --------------------------------------------------------------------------
def load_cycles_from_log(paths):
    cyc = {c: dict(v) for c, v in MEASURED_SEAL_CYCLES.items()}
    found = {}
    for p in paths:
        cols = None
        with open(p, newline="", encoding="utf-8", errors="replace") as f:
            for row in csv.reader(f):
                if not row:
                    continue
                if row[0] == "#COLUMNS" and len(row) > 1 and row[1] == "CRYPTO":
                    cols = row[1:]
                elif row[0] == "CRYPTO":
                    names = cols or ["CRYPTO", "cipher", "op", "size", "n", "cyc_min", "cyc_median"]
                    d = dict(zip(names, row))
                    if d.get("op") != "seal":
                        continue
                    try:
                        found.setdefault((d["cipher"], int(d["size"])), []).append(float(d["cyc_median"]))
                    except (KeyError, ValueError):
                        pass
    for (c, s), vals in found.items():
        if c in cyc and s in SIZES:
            cyc[c][s] = statistics.median(vals)
    print(f"loaded {len(found)} CRYPTO seal medians from {len(paths)} log file(s)")
    return cyc


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--from-log", nargs="*", help="read seal cycle medians from Phase-1 logs instead of the built-in table")
    ap.add_argument("--out", default=os.path.join("results", "simulation"))
    ap.add_argument("--seed", type=int, default=2026)
    ap.add_argument("--no-plots", action="store_true")
    args = ap.parse_args()

    cyc = MEASURED_SEAL_CYCLES
    if args.from_log is not None:
        paths = args.from_log or sorted(glob.glob(os.path.join("results", "raw", "serial_*.csv")))
        cyc = load_cycles_from_log(paths)

    rng = np.random.default_rng(args.seed)
    os.makedirs(os.path.join(args.out, "plots"), exist_ok=True)

    rows = []           # firmware-format ENERGY rows
    meas = {}           # (test, cipher, size) -> list of measured uJ/op above idle
    true = {}           # (test, cipher, size) -> list of true uJ/op above idle
    trace = None

    def emit(test, cipher, size, rep, ops, m, p_idle_meas, work_uJ):
        above = (m["energy_mJ"] - p_idle_meas * ENERGY_WINDOW_S) / ops * 1000.0 if ops else 0.0
        above_t = work_uJ / ops if ops else 0.0
        rows.append(["ENERGY", test, cipher, size, rep, int(ENERGY_WINDOW_S * 1000), ops, m["samples"],
                     f"{m['avg_mA']:.3f}", f"{m['min_mA']:.3f}", f"{m['max_mA']:.3f}", f"{m['avg_V']:.4f}",
                     f"{m['avg_mW']:.2f}", f"{m['energy_mJ']:.3f}",
                     f"{(m['energy_mJ'] / ops * 1000.0) if ops else 0:.3f}", f"{above:.3f}"])
        if not test.startswith("idle"):
            meas.setdefault((test, cipher, size), []).append(above)
            true.setdefault((test, cipher, size), []).append(above_t)

    for rep in range(ENERGY_REPEATS):
        w = idle_window(rng)
        m = measure(w)
        p_idle_m = m["energy_mJ"] / ENERGY_WINDOW_S
        emit("idle", "-", 0, rep, 0, m, p_idle_m, 0.0)
        for c in CPU_CIPHERS:
            for s in SIZES:
                w, ops = cpu_window(rng, c, s, cyc)
                emit("cpu", c, s, rep, ops, measure(w), p_idle_m, w.work_uJ)
        for c in MQTT_CIPHERS:
            for s in SIZES:
                w, ops = mqtt_window(rng, c, s, cyc)
                emit("mqtt", c, s, rep, ops, measure(w), p_idle_m, w.work_uJ)
                if rep == 0 and c == "chacha20-poly1305" and s == 64 and trace is None:
                    i_s, _ = w.ina219()
                    n = int(0.3e6 / DT_US)
                    trace = (w.i[:n].copy(), i_s[: int(0.3 / SAMPLE_PERIOD_S)].copy())
        print(f"repeat {rep + 1}/{ENERGY_REPEATS} done")
    w = idle_window(rng)
    m = measure(w)
    emit("idle_final", "-", 0, ENERGY_REPEATS, 0, m, m["energy_mJ"] / ENERGY_WINDOW_S, 0.0)

    # ---- raw log (firmware format)
    raw_path = os.path.join(args.out, "sim_energy_raw.csv")
    with open(raw_path, "w", newline="", encoding="utf-8") as f:
        wr = csv.writer(f)
        wr.writerow(["META", "simulated", "1"])
        wr.writerow(["META", "source", "simulation/energy_sim.py (virtual INA219, datasheet current model)"])
        wr.writerow(["META", "seed", args.seed])
        wr.writerow(["#COLUMNS", "ENERGY", "test", "cipher", "size", "rep", "duration_ms", "ops", "samples",
                     "avg_mA", "min_mA", "max_mA", "avg_V", "avg_mW", "energy_mJ",
                     "uJ_per_op_total", "uJ_per_op_above_idle"])
        wr.writerows(rows)
        wr.writerow(["DONE"])

    # ---- summary
    summ = []
    for key in sorted(meas, key=lambda k: (k[0], CPU_CIPHERS.index(k[1]) if k[1] in CPU_CIPHERS else 9, k[2])):
        mv, tv = meas[key], true[key]
        m_mean, m_sd = statistics.mean(mv), statistics.stdev(mv)
        t_mean = statistics.mean(tv)
        summ.append(dict(test=key[0], cipher=key[1], size=key[2], ops=None,
                         measured_uJ_per_op=m_mean, measured_sd=m_sd, true_uJ_per_op=t_mean,
                         error_pct=(m_mean - t_mean) / t_mean * 100 if t_mean else float("nan")))
    with open(os.path.join(args.out, "sim_energy_summary.csv"), "w", newline="", encoding="utf-8") as f:
        wr = csv.writer(f)
        wr.writerow(["test", "cipher", "size", "ina219_uJ_per_op_above_idle_mean", "ina219_sd",
                     "true_uJ_per_op_above_idle", "ina219_error_pct"])
        for r in summ:
            wr.writerow([r["test"], r["cipher"], r["size"], f"{r['measured_uJ_per_op']:.3f}",
                         f"{r['measured_sd']:.3f}", f"{r['true_uJ_per_op']:.3f}", f"{r['error_pct']:.1f}"])

    bd = []
    for phy in ["54M", "1M"]:
        for c in MQTT_CIPHERS:
            for s in SIZES:
                b = breakdown(c, s, cyc, phy)
                bd.append(dict(phy=phy, cipher=c, size=s, **b))
    with open(os.path.join(args.out, "sim_message_breakdown.csv"), "w", newline="", encoding="utf-8") as f:
        wr = csv.writer(f)
        wr.writerow(["phy", "cipher", "size", "airtime_us", "stack_cpu_uJ", "encryption_cpu_uJ", "radio_tx_uJ",
                     "total_above_idle_uJ", "overhead_vs_plain_uJ", "overhead_vs_plain_pct",
                     "overhead_cpu_share_pct"])
        for b in bd:
            p = next(x for x in bd if x["phy"] == b["phy"] and x["size"] == b["size"] and x["cipher"] == "plain")
            ov = b["total_uJ"] - p["total_uJ"]
            cpu_part = b["enc_uJ"] - p["enc_uJ"]
            b["ov"], b["ov_pct"] = ov, ov / p["total_uJ"] * 100
            b["cpu_share"] = cpu_part / ov * 100 if ov > 0 else float("nan")
            wr.writerow([b["phy"], b["cipher"], b["size"], f"{b['airtime_us']:.1f}", f"{b['stack_uJ']:.2f}",
                         f"{b['enc_uJ']:.2f}", f"{b['radio_uJ']:.2f}", f"{b['total_uJ']:.2f}",
                         f"{ov:.2f}", f"{b['ov_pct']:.1f}",
                         "" if math.isnan(b["cpu_share"]) else f"{b['cpu_share']:.0f}"])

    idle_rows = [r for r in rows if r[1] == "idle"]
    p_idle = statistics.mean(float(r[12]) for r in idle_rows)
    i_idle = statistics.mean(float(r[8]) for r in idle_rows)
    write_summary_md(args, summ, bd, p_idle, i_idle, cyc)
    if not args.no_plots:
        make_plots(args.out, summ, bd, trace)
    print(f"written to {args.out}")


def write_summary_md(args, summ, bd, p_idle, i_idle, cyc):
    L = []
    L.append("# Energy phase — SIMULATION results\n")
    L.append("> **Simulated, not measured.** The INA219 current sensor was not available. These numbers come from "
             "`simulation/energy_sim.py`: a datasheet current model of the ESP32 driven by the encryption times "
             "measured on the real board, the firmware's Phase-3 schedule, and a virtual INA219. "
             f"Seed {args.seed}. Model and assumptions: `simulation/README.md`.\n")
    L.append(f"Simulated idle (Wi-Fi + MQTT connected, Wi-Fi sleep off): **{i_idle:.1f} mA, {p_idle:.0f} mW** at the 5 V input.\n")
    b64 = next(b for b in bd if b["phy"] == "54M" and b["size"] == 64 and b["cipher"] == "chacha20-poly1305")
    mq = [r for r in summ if r["test"] == "mqtt"]
    sd_max = max(r["measured_sd"] for r in mq)
    L.append("## Key findings\n")
    L.append(f"1. Staying connected costs {p_idle:.0f} mW. At 10 messages/s that is {p_idle / MQTT_RATE_HZ:.0f} mJ of idle energy "
             f"per message, while ChaCha20-Poly1305 adds only {b64['ov']:.1f} µJ per 64 B message "
             f"(**{b64['ov'] / (p_idle / MQTT_RATE_HZ * 1000) * 100:.3f} % of the total**).")
    L.append(f"2. Counting only the active energy above idle, encryption adds +{b64['ov_pct']:.0f} % (64 B, ChaCha20-Poly1305) "
             "and is dominated by the CPU at 54 Mbps, but by the extra bytes on air at 1 Mbps.")
    L.append("3. The virtual INA219 reproduces CPU-loop energy within ~1 %, but for MQTT at 10 msg/s the window-to-window "
             f"drift gives up to ±{sd_max:.0f} µJ/message — larger than the encryption overhead itself. The planned "
             "INA219 method could not have resolved the per-message overhead; a higher message rate or a PPK2/Joulescope is needed.\n")
    L.append("## Energy per message above idle (expected value, 802.11g 54 Mbps)\n")
    L.append("| Payload | Mode | Encryption CPU | MQTT stack CPU | Radio TX | Total | Overhead vs plain |")
    L.append("|---|---|---:|---:|---:|---:|---:|")
    for b in bd:
        if b["phy"] != "54M":
            continue
        ov = "—" if b["cipher"] == "plain" else f"+{b['ov']:.1f} µJ (+{b['ov_pct']:.1f} %)"
        L.append(f"| {b['size']} B | {b['cipher']} | {b['enc_uJ']:.1f} µJ | {b['stack_uJ']:.1f} µJ | "
                 f"{b['radio_uJ']:.1f} µJ | **{b['total_uJ']:.1f} µJ** | {ov} |")
    L.append("\n## Where does the encryption overhead come from? (H3)\n")
    L.append("| PHY rate | Mode, 64 B | Overhead vs plain | Share caused by CPU (encryption) | Share caused by extra bytes on air |")
    L.append("|---|---|---:|---:|---:|")
    for b in bd:
        if b["cipher"] == "plain" or b["size"] != 64:
            continue
        cs = b["cpu_share"]
        L.append(f"| {'802.11g 54 Mbps' if b['phy'] == '54M' else '802.11b 1 Mbps'} | {b['cipher']} | "
                 f"+{b['ov']:.1f} µJ (+{b['ov_pct']:.1f} %) | {cs:.0f} % | {100 - cs:.0f} % |")
    L.append("\n## Virtual INA219 vs. true energy (can the planned method see it?)\n")
    L.append("| Test | Mode | Size | Virtual INA219: µJ/op above idle (mean ± sd, 3 repeats) | True µJ/op (model) | Error of mean |")
    L.append("|---|---|---:|---:|---:|---:|")
    for r in summ:
        L.append(f"| {r['test']} | {r['cipher']} | {r['size']} B | {r['measured_uJ_per_op']:.2f} ± "
                 f"{r['measured_sd']:.2f} | {r['true_uJ_per_op']:.2f} | {r['error_pct']:+.1f} % |")
    L.append("\nBattery reference (as in analyze.py): 2000 mAh @ 3.7 V. "
             "1 µJ per message × 1 million messages = 1 J = 0.075 mAh.\n")
    for b in bd:
        if b["phy"] == "54M" and b["size"] == 64 and b["cipher"] != "plain":
            L.append(f"- {b['cipher']}, 64 B: +{b['ov']:.1f} µJ/message → "
                     f"**{b['ov'] * 1e6 / 1e6 / 3.7 / 3.6:.2f} mAh extra per 1 million messages** "
                     f"({b['ov'] * 1e6 / 1e6 / 3.7 / 3.6 / 2000 * 100:.3f} % of a 2000 mAh battery).")
    L.append("\nInputs (seal, median cycles @ 240 MHz, measured on the board): " +
             ", ".join(f"{c} {cyc[c][64]:.0f}/{cyc[c][1024]:.0f}" for c in cyc if c != "plain") +
             " (64 B / 1024 B).\n")
    with open(os.path.join(args.out, "summary.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(L) + "\n")


def make_plots(out, summ, bd, trace):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    pd = os.path.join(out, "plots")
    note = "SIMULATED (virtual INA219, datasheet current model)"

    # 1. current trace
    if trace is not None:
        i_true, i_ina = trace
        t_true = np.arange(len(i_true)) * DT_US / 1000.0
        t_ina = (np.arange(len(i_ina)) + 1) * SAMPLE_PERIOD_S * 1000.0
        fig, ax = plt.subplots(figsize=(9, 4))
        ax.plot(t_true, i_true, lw=0.4, color="#bbbbbb", label="true current (5 µs model)")
        ax.step(t_ina, i_ina, where="post", lw=1.4, color="#7b1e3a", label="virtual INA219, read every 2 ms")
        ax.set_xlabel("time, ms"); ax.set_ylabel("current at 5 V input, mA")
        ax.set_title("MQTT 10 msg/s, ChaCha20-Poly1305 64 B: each message is a ~0.4 ms burst,\nthe INA219 (4.26 ms averaging) sees only small bumps", fontsize=10)
        ax.set_ylim(100, 215)
        ax.legend(loc="upper center", bbox_to_anchor=(0.5, -0.18), ncol=2, frameon=False)
        fig.text(0.99, 0.01, note, ha="right", fontsize=7, color="#888")
        fig.tight_layout(); fig.savefig(os.path.join(pd, "sim_current_trace.png"), dpi=150); plt.close(fig)

    # 2. per-message breakdown (54 Mbps)
    items = [b for b in bd if b["phy"] == "54M"]
    labels = [f"{b['cipher']}\n{b['size']} B" for b in items]
    x = np.arange(len(items))
    fig, ax = plt.subplots(figsize=(9, 4.5))
    a = np.array([b["stack_uJ"] for b in items]); e = np.array([b["enc_uJ"] for b in items]); r = np.array([b["radio_uJ"] for b in items])
    ax.bar(x, a, color="#cfcfcf", label="MQTT/TCP stack CPU")
    ax.bar(x, e, bottom=a, color=[COLORS[b["cipher"]] for b in items], label="encryption CPU")
    ax.bar(x, r, bottom=a + e, color="#7b1e3a", alpha=0.55, label="radio TX")
    for xi, b in zip(x, items):
        ax.text(xi, b["total_uJ"] + 1, f"{b['total_uJ']:.0f}", ha="center", fontsize=8)
    ax.set_xticks(x); ax.set_xticklabels(labels, fontsize=8)
    ax.set_ylabel("energy per message above idle, µJ")
    ax.set_title("Energy per MQTT message (802.11g 54 Mbps)")
    from matplotlib.patches import Patch
    ax.legend(handles=[Patch(color="#cfcfcf", label="MQTT/TCP stack CPU"),
                       Patch(color=COLORS["chacha20-poly1305"], label="encryption CPU (ChaCha20-Poly1305)"),
                       Patch(color=COLORS["aes128-gcm"], label="encryption CPU (AES-128-GCM)"),
                       Patch(color="#7b1e3a", alpha=0.55, label="radio TX")],
              loc="upper center", bbox_to_anchor=(0.5, -0.2), ncol=2, frameon=False)
    fig.text(0.99, 0.01, note, ha="right", fontsize=7, color="#888")
    fig.tight_layout(); fig.savefig(os.path.join(pd, "sim_energy_per_message.png"), dpi=150); plt.close(fig)

    # 3. CPU per op: INA219 vs true
    cpu = [r_ for r_ in summ if r_["test"] == "cpu" and r_["cipher"] != "plain"]
    x = np.arange(len(cpu))
    fig, ax = plt.subplots(figsize=(9, 4.2))
    ax.bar(x - 0.2, [r_["true_uJ_per_op"] for r_ in cpu], 0.4, color=[COLORS[r_["cipher"]] for r_ in cpu], label="true (model)")
    ax.bar(x + 0.2, [r_["measured_uJ_per_op"] for r_ in cpu], 0.4, yerr=[r_["measured_sd"] for r_ in cpu],
           color="white", edgecolor=[COLORS[r_["cipher"]] for r_ in cpu], hatch="//", capsize=3, label="virtual INA219 (±sd)")
    ax.set_xticks(x); ax.set_xticklabels([f"{r_['cipher']}\n{r_['size']} B" for r_ in cpu], fontsize=8)
    ax.set_yscale("log"); ax.set_ylabel("energy per seal() above idle, µJ (log)")
    ax.set_title("CPU-only encryption loop, 10 s windows")
    ax.legend(loc="upper center", bbox_to_anchor=(0.5, -0.2), ncol=2, frameon=False)
    fig.text(0.99, 0.01, note, ha="right", fontsize=7, color="#888")
    fig.tight_layout(); fig.savefig(os.path.join(pd, "sim_energy_cpu_per_op.png"), dpi=150); plt.close(fig)

    # 4. H3: overhead split CPU vs air, 54M vs 1M, 64 B (two panels, own scales)
    fig, axes = plt.subplots(1, 2, figsize=(9, 4.2))
    for ax, phy, title in zip(axes, ["54M", "1M"], ["802.11g, 54 Mbps", "802.11b, 1 Mbps"]):
        it = [b for b in bd if b["cipher"] != "plain" and b["size"] == 64 and b["phy"] == phy]
        cpu_ov = np.array([b["ov"] * b["cpu_share"] / 100 for b in it]); air_ov = np.array([b["ov"] for b in it]) - cpu_ov
        x = np.arange(len(it))
        ax.bar(x, cpu_ov, 0.6, color=[COLORS[b["cipher"]] for b in it])
        ax.bar(x, air_ov, 0.6, bottom=cpu_ov, color="#7b1e3a", alpha=0.55)
        for xi, b in zip(x, it):
            ax.text(xi, b["ov"] * 1.03, f"+{b['ov']:.1f} µJ\n(+{b['ov_pct']:.1f} %)", ha="center", va="bottom", fontsize=8)
        ax.set_xticks(x); ax.set_xticklabels([b["cipher"] for b in it], fontsize=8)
        ax.set_ylim(0, max(b["ov"] for b in it) * 1.35); ax.set_title(title, fontsize=10)
    axes[0].set_ylabel("extra energy per 64 B message vs plain, µJ")
    from matplotlib.patches import Patch
    fig.legend(handles=[Patch(color="#777", label="encryption on CPU (colour = cipher)"),
                        Patch(color="#7b1e3a", alpha=0.55, label="extra 28 bytes on air (nonce + tag)")],
               loc="lower center", ncol=2, frameon=False)
    fig.suptitle("H3: what causes the energy overhead of encryption?")
    fig.text(0.99, 0.01, note, ha="right", fontsize=7, color="#888")
    fig.tight_layout(rect=(0, 0.08, 1, 1)); fig.savefig(os.path.join(pd, "sim_overhead_cpu_vs_air.png"), dpi=150); plt.close(fig)


if __name__ == "__main__":
    sys.exit(main())
