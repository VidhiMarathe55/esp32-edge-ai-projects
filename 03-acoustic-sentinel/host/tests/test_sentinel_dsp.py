"""Unit tests for firmware/components/sentinel_dsp (compiled for the PC via sentinel.py).

The sounds come from synth.py. They test that each feature and rule does what it
claims; they do not measure real-world accuracy (see README, "Limitations").
"""
import ctypes as C
import sys
from pathlib import Path

import numpy as np
import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import sentinel  # noqa: E402
import synth  # noqa: E402

FS = synth.FS


def labels(x, **cfg):
    config = sentinel.default_config()
    for k, v in cfg.items():
        setattr(config, k, v)
    return [e.label for e in sentinel.Detector(config).run(x)]


def alerting(x):
    return [l for l in labels(x) if l in ("scream", "glass_break", "bang")]


# ---------------- signal processing building blocks ----------------

def test_fft_matches_numpy():
    lib = sentinel.lib()
    lib.sd_fft.argtypes = [C.POINTER(C.c_float), C.POINTER(C.c_float), C.c_int]
    rng = np.random.default_rng(0)
    x = rng.normal(size=512).astype(np.float32)
    re = x.copy()
    im = np.zeros(512, dtype=np.float32)
    lib.sd_fft(re.ctypes.data_as(C.POINTER(C.c_float)), im.ctypes.data_as(C.POINTER(C.c_float)), 512)
    ref = np.fft.fft(x)
    assert np.allclose(re, ref.real, atol=1e-3) and np.allclose(im, ref.imag, atol=1e-3)


def frame_features(x):
    d = sentinel.Detector()
    d.run(synth._to_int16(x), keep_frames=True)
    return d.frames


def test_tone_features():
    t = np.arange(FS) / FS
    f = frame_features(0.5 * np.sin(2 * np.pi * 1000 * t))[10]
    assert f["energy_db"] == pytest.approx(-9.03, abs=0.2)       # RMS of a 0.5 sine
    assert f["centroid_hz"] == pytest.approx(1000, abs=60)
    assert f["tonality"] > 0.9 and f["flatness"] < 0.05
    assert f["periodicity"] > 0.95 and f["f0_hz"] == pytest.approx(1000, rel=0.03)


def test_white_noise_features():
    x = np.random.default_rng(1).normal(0, 0.1, 2 * FS)
    frames = frame_features(x)[5:]
    mean = lambda k: float(np.mean([f[k] for f in frames]))  # noqa: E731
    # a single periodogram of white noise has flatness exp(-0.577) = 0.56
    assert mean("flatness") == pytest.approx(0.56, abs=0.06)
    assert mean("tonality") < 0.05
    assert mean("hf_ratio") == pytest.approx((8000 - 3000) / 8000, abs=0.03)
    assert mean("periodicity") < 0.3


def test_low_pass_noise_is_not_called_periodic():
    rng = np.random.default_rng(2)
    x = np.convolve(rng.normal(size=FS), np.ones(30) / 30, mode="same")
    frames = frame_features(x / np.max(np.abs(x)) * 0.3)
    assert np.mean([f["periodicity"] >= 0.6 for f in frames[2:]]) < 0.2


def test_noise_floor_tracks_room_level():
    d = sentinel.Detector()
    d.run(synth.scene(seconds=4))
    assert d.floor_db == pytest.approx(-58, abs=6)


# ---------------- the classes we alert on ----------------

@pytest.mark.parametrize("f0", [600, 900, 1400])
def test_scream_is_detected(f0):
    x = synth.scene((2.0, synth.scream(f0=f0, seconds=1.0)), seconds=5)
    assert alerting(x) == ["scream"]


@pytest.mark.parametrize("seed,peak", [(2, -10), (9, -24), (11, -16)])
def test_glass_break_is_detected(seed, peak):
    x = synth.scene((2.0, synth.glass_break(dbfs_peak=peak, seed=seed)), seconds=5)
    assert alerting(x) == ["glass_break"]


@pytest.mark.parametrize("tau", [0.04, 0.06, 0.12])
def test_bang_is_detected(tau):
    x = synth.scene((2.0, synth.bang(tau=tau)), seconds=5)
    assert alerting(x) == ["bang"]


def test_event_timing():
    ev = sentinel.Detector().run(synth.scene((2.5, synth.scream(seconds=1.0)), seconds=5))
    assert len(ev) == 1
    assert ev[0].start_s == pytest.approx(2.5, abs=0.05)
    assert ev[0].duration_s == pytest.approx(1.0, abs=0.1)


def test_several_events_in_one_scene():
    x = synth.scene((1.0, synth.bang()), (3.0, synth.glass_break()), (5.0, synth.scream()), seconds=8)
    assert alerting(x) == ["bang", "glass_break", "scream"]


# ---------------- things that must NOT raise an alarm ----------------

def test_normal_speech_does_not_alarm():
    assert alerting(synth.scene((1.0, synth.speech()), seconds=5)) == []


def test_loud_shout_at_normal_pitch_is_not_a_scream():
    assert alerting(synth.scene((2.0, synth.shout()), seconds=5)) == []


def test_pressure_cooker_whistle_is_not_a_scream():
    assert alerting(synth.scene((1.0, synth.whistle()), seconds=6)) == []


def test_fan_switching_on_is_absorbed_into_background():
    x = synth.scene((1.0, synth.fan(9)), seconds=11)
    ls = labels(x)
    assert alerting(x) == [] and len(ls) <= 1


def test_quiet_room_has_no_events():
    assert labels(synth.scene(seconds=10)) == []


def test_thresholds_are_configurable():
    x = synth.scene((2.0, synth.scream(f0=600, seconds=1.0)), seconds=5)
    assert alerting(x) == ["scream"]
    with pytest.raises(AssertionError):
        assert labels(x, scream_min_f0=700.0) == ["scream"]
