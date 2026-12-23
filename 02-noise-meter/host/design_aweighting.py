#!/usr/bin/env python3
"""Design the digital A-weighting filter used by the firmware.

The analog A-weighting curve from IEC 61672-1 has four zeros at 0 Hz and poles at
20.6 Hz (x2), 107.7 Hz, 737.9 Hz and 12194 Hz (x2). We map it to a digital filter
with the bilinear transform, split it into second-order sections, and normalise
the gain to 0 dB at 1 kHz. Prints a C initialiser for noise_core.c.

    python host/design_aweighting.py --fs 48000
"""
import argparse

import numpy as np
from scipy import signal

F1, F2, F3, F4 = 20.598997, 107.65265, 737.86223, 12194.217


def a_weighting_sos(fs: float) -> np.ndarray:
    w = lambda f: 2 * np.pi * f  # noqa: E731
    zeros = [0, 0, 0, 0]
    poles = [-w(F1), -w(F1), -w(F2), -w(F3), -w(F4), -w(F4)]
    z, p, k = signal.bilinear_zpk(zeros, poles, 1.0, fs)
    sos = signal.zpk2sos(z, p, k)
    _, h = signal.sosfreqz(sos, worN=[1000.0], fs=fs)
    sos[0, :3] /= abs(h[0])  # 0 dB at 1 kHz
    return sos


def iec_a_weighting_db(f):
    """Nominal analytic A-weighting in dB (IEC 61672-1, Annex E)."""
    f = np.asarray(f, dtype=float)
    f2 = f * f
    ra = (F4**2 * f2 * f2) / ((f2 + F1**2) * np.sqrt((f2 + F2**2) * (f2 + F3**2)) * (f2 + F4**2))
    return 20 * np.log10(ra) + 2.00


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--fs", type=float, default=48000)
    args = ap.parse_args()
    sos = a_weighting_sos(args.fs)
    print(f"/* A-weighting, fs = {args.fs:.0f} Hz, {len(sos)} biquads: b0 b1 b2 a1 a2 (a0 = 1) */")
    for s in sos:
        print("    {" + ", ".join(f"{v:.12e}f" for v in (s[0], s[1], s[2], s[4], s[5])) + "},")
    freqs = [31.5, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 12500, 16000]
    _, h = signal.sosfreqz(sos, worN=freqs, fs=args.fs)
    print("/* f [Hz]   digital  IEC nominal  error */")
    for f, hv, ref in zip(freqs, 20 * np.log10(np.abs(h)), iec_a_weighting_db(freqs)):
        print(f"/* {f:7.1f}  {hv:7.2f}  {ref:7.2f}  {hv - ref:+.2f} */")


if __name__ == "__main__":
    main()
