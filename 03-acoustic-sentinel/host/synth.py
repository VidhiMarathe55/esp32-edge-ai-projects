"""Synthetic test sounds at 16 kHz (int16). They stand in for real recordings in the unit
tests: they exercise the features each rule relies on, not real-world accuracy."""
from __future__ import annotations

import numpy as np

FS = 16000


def _to_int16(x: np.ndarray) -> np.ndarray:
    return np.clip(np.round(x * 32767), -32768, 32767).astype(np.int16)


def _rms_scale(x: np.ndarray, dbfs: float) -> np.ndarray:
    return x / (np.sqrt(np.mean(x**2)) + 1e-12) * 10 ** (dbfs / 20)


def room(seconds: float, dbfs: float = -58.0, seed: int = 0) -> np.ndarray:
    """Soft room noise: brown-ish noise plus a little 50 Hz mains hum."""
    rng = np.random.default_rng(seed)
    n = int(seconds * FS)
    w = rng.normal(0, 1, n)
    brown = np.cumsum(w)
    brown -= np.convolve(brown, np.ones(400) / 400, mode="same")
    t = np.arange(n) / FS
    x = _rms_scale(brown, 0) + 0.3 * np.sin(2 * np.pi * 50 * t)
    return _rms_scale(x, dbfs)


def scream(seconds: float = 1.2, f0: float = 900.0, dbfs: float = -16.0, seed: int = 1) -> np.ndarray:
    rng = np.random.default_rng(seed)
    t = np.arange(int(seconds * FS)) / FS
    f_inst = f0 * (1 + 0.04 * np.sin(2 * np.pi * 5.5 * t)) * (1 + 0.1 * t / seconds)
    phase = 2 * np.pi * np.cumsum(f_inst) / FS
    x = sum((0.7 ** (k - 1)) * np.sin(k * phase + rng.uniform(0, 6)) for k in range(1, 7) if k * f0 < FS / 2)
    x = x + 0.08 * rng.normal(0, 1, t.size)  # breath noise
    env = np.minimum(1, t / 0.06) * np.minimum(1, (seconds - t) / 0.1)
    return _rms_scale(x * env, dbfs)


def shout(seconds: float = 1.0, f0: float = 190.0, dbfs: float = -18.0) -> np.ndarray:
    """Loud adult voice at a normal pitch: should not count as a scream."""
    return scream(seconds, f0=f0, dbfs=dbfs, seed=3)


def speech(seconds: float = 3.0, f0: float = 140.0, dbfs: float = -32.0, seed: int = 4) -> np.ndarray:
    rng = np.random.default_rng(seed)
    t = np.arange(int(seconds * FS)) / FS
    phase = 2 * np.pi * np.cumsum(f0 * (1 + 0.08 * np.sin(2 * np.pi * 1.3 * t))) / FS
    x = sum(np.sin(k * phase) / k for k in range(1, 25) if k * f0 < 4000)
    syll = np.clip(np.sin(2 * np.pi * 3.5 * t + rng.uniform(0, 6)), 0, None)
    return _rms_scale(x * syll, dbfs)


def glass_break(dbfs_peak: float = -10.0, seed: int = 2) -> np.ndarray:
    """A sharp crack followed by many short, high, inharmonic rings, plus a few later tinkles."""
    rng = np.random.default_rng(seed)
    n = int(1.0 * FS)
    t = np.arange(n) / FS
    x = np.zeros(n)
    x[:40] += rng.normal(0, 1.0, 40) * np.exp(-np.arange(40) / 8)  # crack
    for _ in range(40):
        f = rng.uniform(2800, 7600)
        tau = rng.uniform(0.02, 0.15)
        start = int(rng.choice([0, 0, 0, rng.uniform(0, 0.4)]) * FS)
        seg = np.exp(-(t[: n - start]) / tau) * np.sin(2 * np.pi * f * t[: n - start] + rng.uniform(0, 6))
        x[start:] += rng.uniform(0.2, 0.6) * seg
    x /= np.max(np.abs(x))
    return x * 10 ** (dbfs_peak / 20)


def bang(dbfs_peak: float = -6.0, tau: float = 0.06, seed: int = 5) -> np.ndarray:
    """Door slam / impact: broadband thump, mostly low frequencies, fast decay."""
    rng = np.random.default_rng(seed)
    n = int(0.6 * FS)
    t = np.arange(n) / FS
    noise = rng.normal(0, 1, n)
    k = np.exp(-np.arange(64) / 10.0)  # crude low-pass
    low = np.convolve(noise, k / k.sum(), mode="same")
    x = (low + 0.5 * np.sin(2 * np.pi * 90 * t)) * np.exp(-t / tau)
    x /= np.max(np.abs(x))
    return x * 10 ** (dbfs_peak / 20)


def whistle(seconds: float = 3.0, f: float = 2100.0, dbfs: float = -16.0, seed: int = 6) -> np.ndarray:
    """Pressure-cooker style whistle: one strong tone, a weak overtone, steam hiss."""
    rng = np.random.default_rng(seed)
    t = np.arange(int(seconds * FS)) / FS
    fi = f * (1 + 0.01 * np.sin(2 * np.pi * 3 * t))
    ph = 2 * np.pi * np.cumsum(fi) / FS
    x = np.sin(ph) + 0.1 * np.sin(2 * ph) + 0.15 * rng.normal(0, 1, t.size)
    env = np.minimum(1, t / 0.3)
    return _rms_scale(x * env, dbfs)


def fan(seconds: float = 5.0, dbfs: float = -40.0, seed: int = 7) -> np.ndarray:
    rng = np.random.default_rng(seed)
    t = np.arange(int(seconds * FS)) / FS
    x = rng.normal(0, 1, t.size) + 0.5 * np.sin(2 * np.pi * 120 * t)
    return _rms_scale(x, dbfs)


def scene(*parts: tuple[float, np.ndarray], seconds: float, seed: int = 0) -> np.ndarray:
    """Room noise of `seconds` with each (start_s, sound) added in."""
    x = room(seconds, seed=seed)
    for start, s in parts:
        i = int(start * FS)
        x[i:i + s.size] += s[: x.size - i]
    return _to_int16(x)
