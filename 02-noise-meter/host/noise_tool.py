#!/usr/bin/env python3
"""PC tools for the noise meter, running the firmware's own C core (noise_core.c).

  python host/noise_tool.py wav recording.wav            # levels and warnings for a recording
  python host/noise_tool.py log noise_log.csv            # plot the SD-card log
  python host/noise_tool.py simulate --out docs/sim.png  # synthetic study-room hour, to check the logic
"""
from __future__ import annotations

import argparse
import csv
import sys
from math import gcd

import numpy as np

import noisecore


def load_wav(path: str) -> np.ndarray:
    from scipy.io import wavfile
    from scipy.signal import resample_poly

    fs, x = wavfile.read(path)
    if x.ndim > 1:
        x = x.mean(axis=1)
    if x.dtype == np.int16:
        x = x.astype(np.float64) / 32768.0
    elif x.dtype == np.int32:
        x = x.astype(np.float64) / 2**31
    elif x.dtype == np.uint8:
        x = (x.astype(np.float64) - 128) / 128.0
    else:
        x = x.astype(np.float64)
    if fs != noisecore.SAMPLE_RATE:
        g = gcd(int(fs), noisecore.SAMPLE_RATE)
        x = resample_poly(x, noisecore.SAMPLE_RATE // g, int(fs) // g)
    return np.clip(np.round(x * 32767), -32768, 32767).astype(np.int16)


def analyse(x: np.ndarray, cal: float, limit: float, hold: float):
    meter = noisecore.Meter(cal)
    alert = noisecore.Alert(busy=limit - 10, loud=limit, hysteresis=3.0, hold_s=hold, release_s=3.0)
    t, lv, zones, alarms = [], [], [], []
    bs = noisecore.BLOCK_SAMPLES
    for i in range(0, x.size - bs + 1, bs):
        meter.process(x[i:i + bs])
        level = meter.one_second
        zones.append(alert.update(level, 0.125))
        t.append((i + bs) / noisecore.SAMPLE_RATE)
        lv.append(level)
        alarms.append(alert.alarm)
    return np.array(t), np.array(lv), zones, np.array(alarms), alert


def plot_levels(t, lv, zones, alarms, limit, out, title):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    colors = {"QUIET": "#28c850", "BUSY": "#fa8c1e", "LOUD": "#e62828"}
    fig, ax = plt.subplots(figsize=(10, 3.6), dpi=120)
    ax.plot(t / 60, lv, color="#333", lw=0.8, label="LAeq,1s")
    for z, c in colors.items():
        m = np.array([zz == z for zz in zones])
        ax.scatter((t / 60)[m], lv[m], s=2, color=c, label=z)
    ax.axhline(limit, color="#e62828", ls="--", lw=1, label=f"limit {limit:.0f} dBA")
    ax.axhline(limit - 10, color="#fa8c1e", ls=":", lw=1, label=f"busy {limit - 10:.0f} dBA")
    on = np.where(alarms)[0]
    if on.size:
        ax.fill_between(t / 60, lv.min() - 2, lv.max() + 2, where=alarms, color="#e62828", alpha=0.12,
                        label="warning shown")
    ax.set_xlabel("minutes")
    ax.set_ylabel("dBA")
    ax.set_title(title)
    ax.legend(loc="upper right", fontsize=7, ncol=3)
    ax.grid(alpha=0.3)
    fig.tight_layout()
    fig.savefig(out)
    print(f"wrote {out}")


def cmd_wav(a):
    x = load_wav(a.wav)
    t, lv, zones, alarms, alert = analyse(x, a.cal, a.limit, a.hold)
    print(f"{t[-1]:.1f} s analysed: LAeq,1s median {np.median(lv):.1f} dBA, max {lv.max():.1f} dBA")
    print(f"time in zones: " + ", ".join(f"{z} {100 * zones.count(z) / len(zones):.0f}%" for z in ("QUIET", "BUSY", "LOUD")))
    print(f"warning shown for {alert.alarm_total_s:.1f} s")
    if a.plot:
        plot_levels(t, lv, zones, alarms, a.limit, a.plot, a.wav)


def cmd_log(a):
    rows = list(csv.DictReader(open(a.csv, newline="")))
    if not rows:
        sys.exit("empty log")
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    t = np.array([float(r["uptime_s"]) for r in rows]) / 3600
    leq = np.array([float(r["laeq_dba"]) for r in rows])
    lmax = np.array([float(r["lamax_dba"]) for r in rows])
    fig, ax = plt.subplots(figsize=(10, 3.6), dpi=120)
    ax.plot(t, leq, label="LAeq per interval")
    ax.plot(t, lmax, lw=0.8, alpha=0.7, label="LAmax,125ms")
    ax.plot(t, [float(r["limit_dba"]) for r in rows], "r--", lw=1, label="limit")
    ax.set_xlabel("hours since power-on")
    ax.set_ylabel("dBA")
    ax.legend()
    ax.grid(alpha=0.3)
    fig.tight_layout()
    out = a.out or a.csv.rsplit(".", 1)[0] + ".png"
    fig.savefig(out)
    print(f"{len(rows)} intervals, overall LAeq {10 * np.log10(np.mean(10 ** (leq / 10))):.1f} dBA; wrote {out}")


def synth_study_room(seconds: int, seed: int = 1) -> np.ndarray:
    """Quiet room tone, page turns, and a group that gets loud twice. Full scale = 120 dB SPL."""
    rng = np.random.default_rng(seed)
    fs = noisecore.SAMPLE_RATE
    n = seconds * fs
    room = rng.normal(0, 1, n)
    room = np.convolve(room, np.ones(8) / 8, mode="same")  # soft low-passed hiss
    x = room / np.sqrt(np.mean(room**2)) * 10 ** ((36 - 120) / 20)  # ~36 dB background

    def burst(start_s, dur_s, level_db, f0=180.0):
        i0, i1 = int(start_s * fs), int((start_s + dur_s) * fs)
        tt = np.arange(i1 - i0) / fs
        # voice-like: harmonics with a slow syllable envelope
        env = 0.6 + 0.4 * np.sin(2 * np.pi * 4.0 * tt + rng.uniform(0, 6)) ** 2
        v = sum(np.sin(2 * np.pi * f0 * k * tt + rng.uniform(0, 6)) / k for k in range(1, 12)) * env
        v = v / np.sqrt(np.mean(v**2)) * 10 ** ((level_db - 120) / 20)
        x[i0:i1] += v

    for s in rng.uniform(0, seconds - 2, 25):          # page turns / chairs
        burst(s, 0.3, 52, f0=900)
    burst(120, 90, 50)                                  # quiet discussion
    burst(300, 70, 62)                                  # group gets loud
    burst(500, 4, 66)                                   # one short laugh: should NOT warn
    burst(600, 120, 63, f0=220)                         # loud again
    return np.clip(np.round(x * 32767), -32768, 32767).astype(np.int16)


def cmd_simulate(a):
    x = synth_study_room(a.seconds)
    t, lv, zones, alarms, alert = analyse(x, 120.0, a.limit, a.hold)
    print(f"warning shown for {alert.alarm_total_s:.0f} s of {a.seconds} s")
    plot_levels(t, lv, zones, alarms, a.limit, a.out, "Simulated study room (synthetic audio through the firmware's C core)")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    w = sub.add_parser("wav", help="analyse a WAV recording")
    w.add_argument("wav")
    w.add_argument("--cal", type=float, default=120.0, help="dB SPL at 0 dBFS (default 120)")
    w.add_argument("--limit", type=float, default=55.0)
    w.add_argument("--hold", type=float, default=5.0)
    w.add_argument("--plot", help="save a PNG plot here")
    w.set_defaults(fn=cmd_wav)
    l = sub.add_parser("log", help="plot noise_log.csv from the SD card")
    l.add_argument("csv")
    l.add_argument("--out")
    l.set_defaults(fn=cmd_log)
    s = sub.add_parser("simulate", help="synthetic study-room test")
    s.add_argument("--seconds", type=int, default=900)
    s.add_argument("--limit", type=float, default=55.0)
    s.add_argument("--hold", type=float, default=5.0)
    s.add_argument("--out", default="simulated_study_room.png")
    s.set_defaults(fn=cmd_simulate)
    a = ap.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
