"""Tests for firmware/components/motion_core on synthetic scenes (scenes.py)."""
import sys
from pathlib import Path

import numpy as np
import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import motioncore  # noqa: E402
import scenes  # noqa: E402


def states(frames, **cfg):
    config = motioncore.default_config()
    for k, v in cfg.items():
        setattr(config, k, v)
    return [r["state"] for r in motioncore.Detector(scenes.W, scenes.H, config).run(frames)]


def triggers(frames, **cfg):
    return [i for i, s in enumerate(states(frames, **cfg)) if s == "trigger"]


def test_quiet_scene_never_triggers():
    assert triggers(scenes.to_u8(scenes.frames(100))) == []


def test_animal_crossing_triggers_quickly_and_once():
    t = triggers(scenes.animal_crossing(n=60, start=10))
    assert len(t) >= 1
    assert t[0] <= 10 + 8          # within a few frames of entering the view
    assert all(b - a >= 25 for a, b in zip(t, t[1:]))   # cooldown respected


def test_slow_snake_triggers():
    assert triggers(scenes.snake_crossing()) != []


def test_bounding_box_follows_the_animal():
    res = motioncore.Detector(scenes.W, scenes.H).run(scenes.animal_crossing(n=40, start=5, speed=1.5))
    r = res[30]
    assert r["area"] > 20
    expected_cx = -5 + 1.5 * 25
    assert r["centroid"][0] == pytest.approx(expected_cx, abs=3)
    assert r["bbox"][1] <= scenes.H * 0.55 <= r["bbox"][3]


def test_light_switch_resets_background_instead_of_triggering():
    st = states(scenes.light_switch())
    assert "lighting" in st and "trigger" not in st


def test_slow_exposure_drift_is_ignored():
    assert triggers(scenes.exposure_drift()) == []


def test_flickering_leaves_are_ignored():
    assert triggers(scenes.leaves_flicker()) == []


def test_insect_sized_blobs_are_ignored():
    assert triggers(scenes.insect()) == []


def test_dropped_object_does_not_trigger_and_fades_into_background():
    # it appears but never moves, so the travel check holds it back; the slow
    # background update absorbs it after ~330 frames (about 13 s at 25 fps)
    st = states(scenes.bag_dropped(n=450))
    assert "trigger" not in st
    assert st[-1] == "idle"


def test_confirmation_k_of_n_is_configurable():
    frames = scenes.animal_crossing(n=60, start=10)
    fast = triggers(frames, confirm_k=2, confirm_n=3, min_travel=0.0)[0]
    slow = triggers(frames, confirm_k=5, confirm_n=6, min_travel=0.0)[0]
    assert fast < slow


def test_grid_too_large_is_rejected():
    with pytest.raises(ValueError):
        motioncore.Detector(1000, 10)


def test_rgb565_to_grid_luma():
    white = np.full((72, 128), 0xFFFF, dtype=np.uint16)
    red = np.full((72, 128), 0xF800, dtype=np.uint16)
    assert motioncore.rgb565_to_grid(white, 32, 18).min() >= 247
    assert motioncore.rgb565_to_grid(red, 32, 18).mean() == pytest.approx(248 * 77 / 256, abs=2)
    half = np.zeros((72, 128), dtype=np.uint16)
    half[:, 64:] = 0xFFFF
    g = motioncore.rgb565_to_grid(half, 32, 18)
    assert g[:, :16].max() == 0 and g[:, 16:].min() >= 247
