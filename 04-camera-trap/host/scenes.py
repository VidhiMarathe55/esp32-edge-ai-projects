"""Synthetic luma-grid scenes for testing the motion trigger (96 x 54 by default)."""
from __future__ import annotations

import numpy as np

W, H = 96, 54


def background(seed: int = 0, w: int = W, h: int = H) -> np.ndarray:
    """Night-time ground: dark, with a smooth texture."""
    rng = np.random.default_rng(seed)
    base = rng.normal(0, 1, (h, w))
    k = np.ones(5) / 5
    for _ in range(3):
        base = np.apply_along_axis(lambda r: np.convolve(r, k, mode="same"), 1, base)
        base = np.apply_along_axis(lambda c: np.convolve(c, k, mode="same"), 0, base)
    return 60 + 25 * base / (np.std(base) + 1e-9)


def frames(n: int, seed: int = 0, noise: float = 3.0, w: int = W, h: int = H, bg=None):
    rng = np.random.default_rng(seed + 100)
    bg = background(seed, w, h) if bg is None else bg
    for _ in range(n):
        yield bg + rng.normal(0, noise, bg.shape)


def ellipse(img, cx, cy, rx, ry, value):
    yy, xx = np.mgrid[: img.shape[0], : img.shape[1]]
    m = ((xx - cx) / rx) ** 2 + ((yy - cy) / ry) ** 2 <= 1
    img[m] = value
    return img


def to_u8(frames_):
    return [np.clip(np.round(f), 0, 255).astype(np.uint8) for f in frames_]


def animal_crossing(n=60, start=10, speed=1.2, rx=5, ry=3, value=140, seed=0):
    """A bright (IR-lit) animal walking left to right."""
    out = []
    for i, f in enumerate(frames(n, seed)):
        if i >= start:
            ellipse(f, -rx + speed * (i - start), H * 0.55, rx, ry, value)
        out.append(f)
    return to_u8(out)


def snake_crossing(n=80, start=10, speed=0.6, seed=0):
    """A long thin S-shaped body sliding across slowly."""
    out = []
    yy, xx = np.mgrid[:H, :W]
    for i, f in enumerate(frames(n, seed)):
        if i >= start:
            head = speed * (i - start)
            for s in np.linspace(0, 22, 60):
                x = head - s
                y = H * 0.5 + 3 * np.sin((x + 0.3 * i) / 3.0)
                f[(xx - x) ** 2 + (yy - y) ** 2 <= 1.6] = 120
        out.append(f)
    return to_u8(out)


def light_switch(n=40, at=15, jump=70, seed=0):
    return to_u8([f + (jump if i >= at else 0) for i, f in enumerate(frames(n, seed))])


def exposure_drift(n=120, per_frame=0.6, seed=0):
    return to_u8([f + per_frame * i for i, f in enumerate(frames(n, seed))])


def leaves_flicker(n=80, seed=0):
    """A few single cells toggling at random, like leaves or rain drops."""
    rng = np.random.default_rng(seed + 7)
    spots = rng.integers(0, [H, W], size=(12, 2))
    out = []
    for f in frames(n, seed):
        for (r, c) in spots:
            if rng.random() < 0.5:
                f[r, c] += 60
        out.append(f)
    return to_u8(out)


def insect(n=60, seed=0):
    out = []
    for i, f in enumerate(frames(n, seed)):
        f[20, (5 + 2 * i) % W] = 200
        out.append(f)
    return to_u8(out)


def bag_dropped(n=150, at=10, seed=0):
    """Something appears and then never moves again."""
    out = []
    for i, f in enumerate(frames(n, seed)):
        if i >= at:
            ellipse(f, 50, 30, 6, 4, 150)
        out.append(f)
    return to_u8(out)
