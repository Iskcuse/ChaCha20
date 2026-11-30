#!/usr/bin/env python3
"""
Turn raw benchmark logs into summary tables and plots.

    pip install -r tools/requirements.txt
    python analysis/analyze.py                       # all files in results/raw/
    python analysis/analyze.py results/raw/run1.csv  # specific files

Outputs
    results/crypto_summary.csv   results/mqtt_summary.csv   results/energy_summary.csv
    results/summary.md           (Markdown tables, paste into README / report)
    results/plots/*.png

The firmware prints rows like  "CRYPTO,chacha20-poly1305,seal,64,200,..."  and
announces the column names with "#COLUMNS,<TYPE>,col1,col2,...". This script
splits every log line by its record type and builds one table per type.
"""
from __future__ import annotations

import argparse
import glob
import os
import sys
from collections import defaultdict

import matplotlib

matplotlib.use("Agg")  # no window needed
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
import pandas as pd  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
RESULTS = os.path.join(ROOT, "results")
PLOTS = os.path.join(RESULTS, "plots")

# Column names, used if a log has no "#COLUMNS" header for that record type.
DEFAULT_COLUMNS = {
    "META": ["key", "value"],
    "CRYPTO": ["cipher", "op", "size", "n", "cyc_min", "cyc_median", "cyc_mean", "cyc_p95",
               "cyc_max", "us_median", "cycles_per_byte", "mbytes_per_s"],
    "MQTT_RAW": ["cipher", "size", "wire_len", "seq", "rtt_us", "enc_us", "dec_us", "ok"],
    "MQTT": ["cipher", "size", "wire_len", "sent", "received", "lost", "rtt_min_us",
             "rtt_median_us", "rtt_mean_us", "rtt_p95_us", "rtt_max_us", "enc_median_us",
             "dec_median_us"],
    "ENERGY": ["test", "cipher", "size", "rep", "duration_ms", "ops", "samples", "avg_mA",
               "min_mA", "max_mA", "avg_V", "avg_mW", "energy_mJ", "uJ_per_op_total",
               "uJ_per_op_above_idle"],
}

# ---- Chart style: one fixed color per cipher (color follows the entity) ----
SURFACE = "#fcfcfb"
TEXT = "#0b0b0b"
TEXT_2 = "#52514e"
GRID = "#e4e3df"
CIPHER_COLORS = {
    "plain": "#8a8986",              # neutral gray = the unencrypted baseline
    "chacha20": "#2a78d6",           # blue
    "chacha20-poly1305": "#eb6834",  # orange
    "aes128-gcm": "#1baf7a",         # aqua
    "aes128-ctr": "#eda100",         # yellow
    "mbedtls-chachapoly": "#e87ba4", # magenta
}
CIPHER_ORDER = list(CIPHER_COLORS)
CIPHER_LABELS = {
    "plain": "Plain (no encryption)",
    "chacha20": "ChaCha20 (software)",
    "chacha20-poly1305": "ChaCha20-Poly1305 (software)",
    "aes128-gcm": "AES-128-GCM (HW AES)",
    "aes128-ctr": "AES-128-CTR (HW AES)",
    "mbedtls-chachapoly": "ChaCha20-Poly1305 (mbedTLS)",
}

BATTERY_MAH = 2000
BATTERY_V = 3.7


def style_axes(ax, title: str, xlabel: str, ylabel: str) -> None:
    ax.set_facecolor(SURFACE)
    ax.set_title(title, loc="left", fontsize=12, color=TEXT, pad=12)
    ax.set_xlabel(xlabel, color=TEXT_2)
    ax.set_ylabel(ylabel, color=TEXT_2)
    ax.tick_params(colors=TEXT_2, labelsize=9)
    ax.grid(True, axis="y", color=GRID, linewidth=0.8)
    ax.set_axisbelow(True)
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
    for side in ("left", "bottom"):
        ax.spines[side].set_color(GRID)


def legend_below(ax, n: int) -> None:
    """Legend under the plot so it never covers bars or whiskers."""
    ax.legend(frameon=False, fontsize=9, labelcolor=TEXT_2, loc="upper center",
              bbox_to_anchor=(0.5, -0.16), ncol=min(n, 3))


def new_figure(width: float = 8, height: float = 4.8):
    fig, ax = plt.subplots(figsize=(width, height), dpi=150)
    fig.patch.set_facecolor(SURFACE)
    return fig, ax


def save(fig, name: str) -> None:
    os.makedirs(PLOTS, exist_ok=True)
    path = os.path.join(PLOTS, name)
    fig.tight_layout()
    fig.savefig(path, facecolor=SURFACE)
    plt.close(fig)
    print(f"  wrote {os.path.relpath(path, ROOT)}")


def ordered(ciphers) -> list[str]:
    known = [c for c in CIPHER_ORDER if c in set(ciphers)]
    return known + sorted(set(ciphers) - set(known))


# --------------------------------------------------------------------------- #
# Parsing
# --------------------------------------------------------------------------- #
def parse_logs(paths: list[str]) -> dict[str, pd.DataFrame]:
    columns = dict(DEFAULT_COLUMNS)
    rows: dict[str, list[list[str]]] = defaultdict(list)

    for path in paths:
        with open(path, encoding="utf-8", errors="replace") as fh:
            for raw in fh:
                line = raw.strip()
                if not line:
                    continue
                parts = line.split(",")
                if parts[0] == "#COLUMNS" and len(parts) > 2:
                    columns[parts[1]] = parts[2:]
                    continue
                kind = parts[0]
                if kind not in columns:
                    continue
                cols = columns[kind]
                values = parts[1:]
                if kind == "META":  # value may itself contain commas
                    values = [values[0], ",".join(values[1:])] if values else []
                if len(values) != len(cols):
                    continue  # partial line (e.g. logger started mid-line)
                rows[kind].append(values)

    tables = {}
    for kind, data in rows.items():
        df = pd.DataFrame(data, columns=columns[kind]).drop_duplicates()
        for col in df.columns:
            if col not in ("cipher", "op", "test", "key", "value"):
                df[col] = pd.to_numeric(df[col], errors="coerce")
        tables[kind] = df.reset_index(drop=True)
    return tables


# --------------------------------------------------------------------------- #
# Phase 1: crypto micro-benchmark
# --------------------------------------------------------------------------- #
def analyse_crypto(df: pd.DataFrame, md: list[str]) -> None:
    # Several boots/log files give several rows per (cipher, op, size).
    # Combine them: median of the per-run medians, plus the number of runs.
    keys = ["cipher", "op", "size"]
    runs = df.groupby(keys).size().rename("runs")
    df = df.groupby(keys, as_index=False).median(numeric_only=True)
    df = df.merge(runs.reset_index(), on=keys)
    df.to_csv(os.path.join(RESULTS, "crypto_summary.csv"), index=False)

    # Plot 1: time per encryption vs payload size
    fig, ax = new_figure()
    seal = df[df.op == "seal"]
    for c in ordered(seal.cipher.unique()):
        d = seal[seal.cipher == c].sort_values("size")
        ax.plot(d["size"], d["us_median"], marker="o", markersize=5, linewidth=2,
                color=CIPHER_COLORS.get(c, TEXT_2), label=CIPHER_LABELS.get(c, c))
    ax.set_xscale("log", base=2)
    ax.set_yscale("log")
    ax.set_xticks(sorted(seal["size"].unique()))
    ax.get_xaxis().set_major_formatter(matplotlib.ticker.ScalarFormatter())
    style_axes(ax, "Encryption time per message (median, lower is better)",
               "Payload size (bytes)", "Time (µs, log scale)")
    ax.legend(frameon=False, fontsize=9, labelcolor=TEXT_2)
    save(fig, "crypto_time_vs_size.png")

    # Plot 2: cycles per byte (shows the fixed per-call cost being amortised)
    fig, ax = new_figure()
    for c in ordered(seal.cipher.unique()):
        if c == "plain":
            continue
        d = seal[seal.cipher == c].sort_values("size")
        ax.plot(d["size"], d["cycles_per_byte"], marker="o", markersize=5, linewidth=2,
                color=CIPHER_COLORS.get(c, TEXT_2), label=CIPHER_LABELS.get(c, c))
    ax.set_xscale("log", base=2)
    ax.set_xticks(sorted(seal["size"].unique()))
    ax.get_xaxis().set_major_formatter(matplotlib.ticker.ScalarFormatter())
    ax.set_ylim(bottom=0)
    style_axes(ax, "CPU cycles per byte (encryption)", "Payload size (bytes)",
               "Cycles / byte")
    ax.legend(frameon=False, fontsize=9, labelcolor=TEXT_2)
    save(fig, "crypto_cycles_per_byte.png")

    # Markdown table: µs for seal at each size
    pivot = seal.pivot_table(index="cipher", columns="size", values="us_median")
    pivot = pivot.reindex(ordered(pivot.index))
    md.append("## Phase 1 - encryption time (median µs, seal)\n")
    md.append(f"Runs combined: {int(df['runs'].min())}-{int(df['runs'].max())} "
              "per cell (median of the per-run medians).\n")
    md.append("| Cipher | " + " | ".join(f"{int(s)} B" for s in pivot.columns) + " |")
    md.append("|---|" + "---:|" * len(pivot.columns))
    for c, row in pivot.iterrows():
        md.append(f"| {CIPHER_LABELS.get(c, c)} | "
                  + " | ".join(f"{v:.1f}" for v in row.values) + " |")
    big = seal[seal["size"] == seal["size"].max()].set_index("cipher")
    md.append(f"\nThroughput at {int(seal['size'].max())} B: "
              + ", ".join(f"{CIPHER_LABELS.get(c, c)} {big.loc[c, 'mbytes_per_s']:.2f} MB/s"
                          for c in ordered(big.index)) + "\n")


# --------------------------------------------------------------------------- #
# Phase 2: MQTT latency
# --------------------------------------------------------------------------- #
def analyse_mqtt(summary: pd.DataFrame | None, raw: pd.DataFrame | None, md: list[str]) -> None:
    if raw is not None and not raw.empty:
        ok = raw[raw.ok == 1].copy()
        ok["e2e_us"] = ok["rtt_us"] + ok["dec_us"]
        agg = ok.groupby(["cipher", "size"]).agg(
            wire_len=("wire_len", "first"),
            n=("rtt_us", "size"),
            rtt_median_us=("rtt_us", "median"),
            rtt_p25_us=("rtt_us", lambda s: s.quantile(0.25)),
            rtt_p75_us=("rtt_us", lambda s: s.quantile(0.75)),
            rtt_p95_us=("rtt_us", lambda s: s.quantile(0.95)),
            e2e_median_us=("e2e_us", "median"),
            enc_median_us=("enc_us", "median"),
            dec_median_us=("dec_us", "median"),
        ).reset_index()
        lost = raw.groupby(["cipher", "size"]).ok.apply(lambda s: int((s == 0).sum()))
        agg = agg.merge(lost.rename("failed").reset_index(), on=["cipher", "size"])
    elif summary is not None and not summary.empty:
        agg = summary.rename(columns={"received": "n", "lost": "failed"}).copy()
        agg["e2e_median_us"] = agg["rtt_median_us"] + agg["dec_median_us"]
        agg["rtt_p25_us"] = np.nan
        agg["rtt_p75_us"] = np.nan
    else:
        return

    agg["crypto_us"] = agg["enc_median_us"] + agg["dec_median_us"]
    agg["crypto_share_pct"] = 100 * agg["crypto_us"] / agg["e2e_median_us"]
    base = agg[agg.cipher == "plain"].set_index("size")["e2e_median_us"]
    agg["overhead_vs_plain_us"] = agg.apply(
        lambda r: r.e2e_median_us - base.get(r["size"], np.nan), axis=1)
    agg.to_csv(os.path.join(RESULTS, "mqtt_summary.csv"), index=False)

    ciphers = ordered(agg.cipher.unique())
    sizes = sorted(agg["size"].unique())
    x = np.arange(len(sizes))
    width = 0.8 / len(ciphers)

    # Plot 3: median RTT per size and cipher, whisker = p95
    fig, ax = new_figure()
    for i, c in enumerate(ciphers):
        d = agg[agg.cipher == c].set_index("size").reindex(sizes)
        pos = x - 0.4 + width * (i + 0.5)
        ax.bar(pos, d["rtt_median_us"] / 1000, width * 0.92, color=CIPHER_COLORS.get(c, TEXT_2),
               label=CIPHER_LABELS.get(c, c), zorder=2)
        ax.vlines(pos, d["rtt_median_us"] / 1000, d["rtt_p95_us"] / 1000, color=TEXT_2,
                  linewidth=1, zorder=3)
    ax.set_xticks(x, [f"{s} B" for s in sizes])
    style_axes(ax, "MQTT round-trip time (bar = median, line = 95th percentile)",
               "Payload size (bytes, before encryption)", "Round-trip time (ms)")
    legend_below(ax, len(ciphers))
    save(fig, "mqtt_rtt.png")

    # Plot 4: share of the round trip spent on crypto
    fig, ax = new_figure()
    enc_ciphers = [c for c in ciphers if c != "plain"]
    w2 = 0.8 / max(len(enc_ciphers), 1)
    for i, c in enumerate(enc_ciphers):
        d = agg[agg.cipher == c].set_index("size").reindex(sizes)
        pos = x - 0.4 + w2 * (i + 0.5)
        ax.bar(pos, d["crypto_share_pct"], w2 * 0.92, color=CIPHER_COLORS.get(c, TEXT_2),
               label=CIPHER_LABELS.get(c, c), zorder=2)
        for p, v in zip(pos, d["crypto_share_pct"]):
            if np.isfinite(v):
                ax.text(p, v, f"{v:.2f}%", ha="center", va="bottom", fontsize=7, color=TEXT_2)
    ax.set_xticks(x, [f"{s} B" for s in sizes])
    style_axes(ax, "Share of the MQTT round trip spent encrypting + decrypting",
               "Payload size (bytes)", "% of end-to-end latency")
    legend_below(ax, len(enc_ciphers))
    save(fig, "mqtt_crypto_share.png")

    md.append("## Phase 2 - MQTT end-to-end latency (median)\n")
    md.append("| Cipher | Payload | On wire | RTT median (ms) | RTT p95 (ms) | "
              "Enc + dec (µs) | Crypto share | Overhead vs plain (ms) | Failed |")
    md.append("|---|---:|---:|---:|---:|---:|---:|---:|---:|")
    for _, r in agg.sort_values(["size", "cipher"],
                                key=lambda s: s.map(lambda v: CIPHER_ORDER.index(v)
                                                    if v in CIPHER_ORDER else v)).iterrows():
        md.append(f"| {CIPHER_LABELS.get(r.cipher, r.cipher)} | {int(r['size'])} B | "
                  f"{int(r.wire_len)} B | {r.rtt_median_us / 1000:.2f} | "
                  f"{r.rtt_p95_us / 1000:.2f} | {r.crypto_us:.1f} | {r.crypto_share_pct:.2f}% | "
                  f"{r.overhead_vs_plain_us / 1000:+.2f} | {int(r.failed)} |")
    md.append("")


# --------------------------------------------------------------------------- #
# Phase 3: energy
# --------------------------------------------------------------------------- #
def analyse_energy(df: pd.DataFrame, md: list[str]) -> None:
    idle = df[df.test == "idle"]
    p_idle = idle["avg_mW"].mean()
    p_idle_sd = idle["avg_mW"].std(ddof=1) if len(idle) > 1 else 0.0

    work = df[df.test != "idle"].copy()
    # Recompute "above idle" from ALL idle windows (incl. the final drift check).
    work["uJ_above_idle"] = (work["energy_mJ"] - p_idle * work["duration_ms"] / 1000) \
        * 1000 / work["ops"]
    agg = work.groupby(["test", "cipher", "size"]).agg(
        reps=("rep", "count"),
        avg_mA=("avg_mA", "mean"),
        avg_mW=("avg_mW", "mean"),
        ops=("ops", "mean"),
        uJ_per_op=("uJ_above_idle", "mean"),
        uJ_per_op_sd=("uJ_above_idle", "std"),
    ).reset_index()

    # Overhead vs plain, and battery impact
    plain = agg[agg.cipher == "plain"].set_index(["test", "size"])["uJ_per_op"]
    agg["extra_uJ_vs_plain"] = agg.apply(
        lambda r: r.uJ_per_op - plain.get((r.test, r["size"]), np.nan), axis=1)
    agg["overhead_pct"] = agg.apply(
        lambda r: 100 * r.extra_uJ_vs_plain / plain.get((r.test, r["size"]), np.nan), axis=1)
    # extra charge needed for one million messages, in mAh of a 3.7 V battery
    agg["extra_mAh_per_1M_msgs"] = agg["extra_uJ_vs_plain"] * 1e6 / 1e6 / BATTERY_V / 3.6
    agg.to_csv(os.path.join(RESULTS, "energy_summary.csv"), index=False)

    # Plot 5: energy per published message above idle
    mq = agg[agg.test == "mqtt"]
    if not mq.empty:
        ciphers = ordered(mq.cipher.unique())
        sizes = sorted(mq["size"].unique())
        x = np.arange(len(sizes))
        width = 0.8 / len(ciphers)
        fig, ax = new_figure()
        for i, c in enumerate(ciphers):
            d = mq[mq.cipher == c].set_index("size").reindex(sizes)
            pos = x - 0.4 + width * (i + 0.5)
            ax.bar(pos, d["uJ_per_op"], width * 0.92, color=CIPHER_COLORS.get(c, TEXT_2),
                   label=CIPHER_LABELS.get(c, c), zorder=2)
            ax.errorbar(pos, d["uJ_per_op"], yerr=d["uJ_per_op_sd"].fillna(0), fmt="none",
                        ecolor=TEXT_2, elinewidth=1, capsize=3, zorder=3)
        ax.set_xticks(x, [f"{s} B" for s in sizes])
        style_axes(ax, "Energy per published MQTT message, above idle (± 1 SD)",
                   "Payload size (bytes)", "Energy (µJ / message)")
        legend_below(ax, len(ciphers))
        save(fig, "energy_per_message.png")

    # Plot 6: CPU-only energy per encryption
    cpu = agg[agg.test == "cpu"]
    if not cpu.empty:
        ciphers = ordered(cpu.cipher.unique())
        fig, ax = new_figure(7, 4.2)
        ax.bar(range(len(ciphers)), [cpu[cpu.cipher == c].uJ_per_op.iloc[0] for c in ciphers],
               0.6, color=[CIPHER_COLORS.get(c, TEXT_2) for c in ciphers], zorder=2)
        ax.errorbar(range(len(ciphers)),
                    [cpu[cpu.cipher == c].uJ_per_op.iloc[0] for c in ciphers],
                    yerr=[np.nan_to_num(cpu[cpu.cipher == c].uJ_per_op_sd.iloc[0])
                          for c in ciphers],
                    fmt="none", ecolor=TEXT_2, elinewidth=1, capsize=3, zorder=3)
        ax.set_xticks(range(len(ciphers)), [CIPHER_LABELS.get(c, c) for c in ciphers],
                      rotation=12, ha="right", fontsize=8)
        size = int(cpu["size"].iloc[0])
        style_axes(ax, f"CPU energy per {size}-byte operation, above idle (no radio)",
                   "", "Energy (µJ / operation)")
        save(fig, "energy_cpu_per_op.png")

    md.append("## Phase 3 - energy\n")
    md.append(f"Idle baseline (Wi-Fi + MQTT connected): **{p_idle:.1f} mW** "
              f"(SD {p_idle_sd:.1f} mW over {len(idle)} windows)\n")
    md.append("| Test | Cipher | Payload | Avg current (mA) | Energy / op above idle (µJ) | "
              "Extra vs plain (µJ) | Overhead | Extra mAh per 1M msgs |")
    md.append("|---|---|---:|---:|---:|---:|---:|---:|")
    agg["_order"] = agg.cipher.map(lambda c: CIPHER_ORDER.index(c) if c in CIPHER_ORDER else 99)
    for _, r in agg.sort_values(["test", "size", "_order"]).iterrows():
        md.append(f"| {r.test} | {CIPHER_LABELS.get(r.cipher, r.cipher)} | {int(r['size'])} B | "
                  f"{r.avg_mA:.1f} | {r.uJ_per_op:.3f} ± {np.nan_to_num(r.uJ_per_op_sd):.3f} | "
                  f"{r.extra_uJ_vs_plain:+.3f} | {r.overhead_pct:+.1f}% | "
                  f"{r.extra_mAh_per_1M_msgs:+.3f} |")
    md.append(f"\nBattery reference: {BATTERY_MAH} mAh at {BATTERY_V} V = "
              f"{BATTERY_MAH * BATTERY_V * 3.6 / 1000:.2f} kJ.\n")


# --------------------------------------------------------------------------- #
def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("logs", nargs="*", help="log files (default: results/raw/*)")
    args = ap.parse_args()

    paths = args.logs or sorted(glob.glob(os.path.join(RESULTS, "raw", "*.csv"))
                                + glob.glob(os.path.join(RESULTS, "raw", "*.log")))
    if not paths:
        print("No log files found. Record some with tools/serial_logger.py first.")
        return 1
    print("Reading:", *[os.path.relpath(p, ROOT) for p in paths], sep="\n  ")

    tables = parse_logs(paths)
    os.makedirs(RESULTS, exist_ok=True)
    md = ["# Benchmark results\n", "_Generated by analysis/analyze.py from: "
          + ", ".join(os.path.basename(p) for p in paths) + "_\n"]

    meta = tables.get("META")
    if meta is not None and not meta.empty:
        md.append("| Setting | Value |\n|---|---|")
        for _, r in meta.drop_duplicates("key", keep="last").iterrows():
            md.append(f"| {r.key} | {r.value} |")
        md.append("")

    if "CRYPTO" in tables:
        analyse_crypto(tables["CRYPTO"], md)
    if "MQTT" in tables or "MQTT_RAW" in tables:
        analyse_mqtt(tables.get("MQTT"), tables.get("MQTT_RAW"), md)
    if "ENERGY" in tables:
        analyse_energy(tables["ENERGY"], md)

    with open(os.path.join(RESULTS, "summary.md"), "w", encoding="utf-8") as fh:
        fh.write("\n".join(md) + "\n")
    print("  wrote results/summary.md")
    return 0


if __name__ == "__main__":
    sys.exit(main())
