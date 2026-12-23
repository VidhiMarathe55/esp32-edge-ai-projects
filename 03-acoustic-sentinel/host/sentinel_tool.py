#!/usr/bin/env python3
"""PC tools for the acoustic sentinel, running the firmware's own C detector.

  python host/sentinel_tool.py wav clip.wav [--features out.csv] [--plot out.png]
  python host/sentinel_tool.py demo --out docs/demo_scene.png      # synthetic scene, for a quick look
  python host/sentinel_tool.py label /sdcard/events/events.csv     # play back SD clips and type the true label

Tune thresholds with --set name=value (fields of sd_config_t, e.g. --set scream_min_f0=400).
"""
from __future__ import annotations

import argparse
import csv
import sys
from dataclasses import asdict
from math import gcd
from pathlib import Path

import numpy as np

import sentinel
import synth


def load_wav(path: str) -> np.ndarray:
    from scipy.io import wavfile
    from scipy.signal import resample_poly

    fs, x = wavfile.read(path)
    if x.ndim > 1:
        x = x.mean(axis=1)
    if x.dtype == np.int16:
        x = x.astype(np.float64) / 32768
    elif x.dtype == np.int32:
        x = x.astype(np.float64) / 2**31
    elif x.dtype == np.uint8:
        x = (x.astype(np.float64) - 128) / 128
    if fs != sentinel.SAMPLE_RATE:
        g = gcd(int(fs), sentinel.SAMPLE_RATE)
        x = resample_poly(x, sentinel.SAMPLE_RATE // g, int(fs) // g)
    return np.clip(np.round(x * 32767), -32768, 32767).astype(np.int16)


def make_config(settings: list[str]):
    cfg = sentinel.default_config()
    for s in settings or []:
        k, v = s.split("=", 1)
        if not hasattr(cfg, k):
            sys.exit(f"unknown setting {k}; valid: {[f for f, _ in cfg._fields_]}")
        setattr(cfg, k, float(v))
    return cfg


def plot(x: np.ndarray, det: sentinel.Detector, out: str, title: str):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    fs = sentinel.SAMPLE_RATE
    fig, (a1, a2) = plt.subplots(2, 1, figsize=(10, 5), dpi=120, sharex=True, gridspec_kw={"height_ratios": [2, 1]})
    a1.specgram(x.astype(float) / 32768, NFFT=512, Fs=fs, noverlap=256, cmap="magma", vmin=-130, vmax=-20)
    a1.set_ylabel("Hz")
    a1.set_title(title)
    t = np.arange(len(det.frames)) * sentinel.HOP / fs + 512 / fs
    a2.plot(t, [f["energy_db"] for f in det.frames], lw=0.8, label="frame level (dBFS)")
    a2.plot(t, [f["floor_db"] for f in det.frames], lw=0.8, ls="--", label="noise floor")
    colors = {"scream": "#e62828", "glass_break": "#fa8c1e", "bang": "#d4b000", "other": "#888888"}
    for e in det.events:
        for ax in (a1, a2):
            ax.axvspan(e.start_s, e.start_s + e.duration_s, color=colors[e.label], alpha=0.25)
        if e.label != "other":
            a2.text(e.start_s, -8, e.label, fontsize=8, color=colors[e.label])
    a2.set_ylim(-80, 0)
    a2.text(0.01, 0.9, "grey = loud but not an alarm class ('other')", transform=a2.transAxes, fontsize=7, color="#666")
    a2.set_xlabel("seconds")
    a2.set_ylabel("dBFS")
    a2.legend(loc="lower right", fontsize=7)
    fig.tight_layout()
    fig.savefig(out)
    print(f"wrote {out}")


def cmd_wav(a):
    x = load_wav(a.wav)
    det = sentinel.Detector(make_config(a.set))
    det.run(x, keep_frames=bool(a.plot))
    for e in det.events:
        print(f"{e.start_s:7.2f}s  {e.label:11s} {e.duration_s:5.2f}s  +{e.peak_rel_db:4.1f} dB  attack {e.attack_s * 1000:4.0f} ms"
              f"  voiced {e.voiced_frac:.2f}  f0 {e.mean_f0_hz:5.0f}  hf {e.hf_ratio:.2f}  tonal {e.tonality:.2f}")
    if not det.events:
        print("no events")
    if a.features:
        with open(a.features, "w", newline="") as f:
            w = csv.DictWriter(f, fieldnames=list(asdict(det.events[0]).keys()) if det.events else ["label"])
            w.writeheader()
            for e in det.events:
                w.writerow(asdict(e))
        print(f"wrote {a.features}")
    if a.plot:
        plot(x, det, a.plot, Path(a.wav).name)


def cmd_demo(a):
    x = synth.scene((1.0, synth.speech(seconds=2.5)), (4.5, synth.bang()), (6.0, synth.whistle(seconds=2.0)),
                    (9.0, synth.glass_break()), (11.0, synth.scream(seconds=1.2)), seconds=13)
    det = sentinel.Detector()
    det.run(x, keep_frames=True)
    for e in det.events:
        print(f"{e.start_s:6.2f}s {e.label}")
    plot(x, det, a.out, "Synthetic scene: speech, bang, cooker whistle, glass break, scream (C detector)")


def cmd_label(a):
    """Walk through events.csv from the SD card and fill in the true_label column."""
    path = Path(a.csv)
    rows = list(csv.DictReader(path.open(newline="")))
    for r in rows:
        if r.get("true_label"):
            continue
        clip = path.parent / r["clip"] if r.get("clip") else None
        print(f"\n{r['uptime_s']}s  detector said: {r['label']}   clip: {clip or '-'}")
        if clip and clip.exists():
            try:
                import simpleaudio  # optional

                simpleaudio.WaveObject.from_wave_file(str(clip)).play().wait_done()
            except Exception:
                print("  (install simpleaudio to play clips here, or open the WAV yourself)")
        r["true_label"] = input("  true label [scream/glass_break/bang/other/skip]: ").strip() or "skip"
    with path.open("w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=rows[0].keys())
        w.writeheader()
        w.writerows(rows)
    print(f"saved {path}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    w = sub.add_parser("wav")
    w.add_argument("wav")
    w.add_argument("--features")
    w.add_argument("--plot")
    w.add_argument("--set", action="append", metavar="NAME=VALUE")
    w.set_defaults(fn=cmd_wav)
    d = sub.add_parser("demo")
    d.add_argument("--out", default="demo_scene.png")
    d.set_defaults(fn=cmd_demo)
    l = sub.add_parser("label")
    l.add_argument("csv")
    l.set_defaults(fn=cmd_label)
    a = ap.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
