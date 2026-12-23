"""Tests for firmware/components/noise_core (compiled for the PC via noisecore.py)."""
import sys
from pathlib import Path

import numpy as np
import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import noisecore  # noqa: E402
from design_aweighting import iec_a_weighting_db  # noqa: E402

FS = noisecore.SAMPLE_RATE


def sine(freq, dbfs_peak=-6.0, seconds=2.0, fs=FS):
    t = np.arange(int(seconds * fs)) / fs
    amp = 32767 * 10 ** (dbfs_peak / 20)
    return np.round(amp * np.sin(2 * np.pi * freq * t)).astype(np.int16)


def steady_level(samples, cal=0.0):
    m = noisecore.Meter(cal)
    levels = m.process_blocks(samples)
    return float(np.mean(levels[4:]))  # skip filter settling


def test_full_scale_1khz_sine_is_minus_3_dbfs():
    # RMS of a full-scale sine is 1/sqrt(2) -> -3.01 dBFS; A-weighting is 0 dB at 1 kHz
    assert steady_level(sine(1000, dbfs_peak=0.0)) == pytest.approx(-3.01, abs=0.05)


@pytest.mark.parametrize("freq,tol", [(31.5, 0.6), (63, 0.3), (125, 0.2), (250, 0.2), (500, 0.2),
                                      (1000, 0.1), (2000, 0.2), (4000, 0.2), (8000, 0.8)])
def test_a_weighting_matches_iec_curve(freq, tol):
    ref_1k = steady_level(sine(1000, seconds=3.0))
    got = steady_level(sine(freq, seconds=3.0)) - ref_1k
    assert got == pytest.approx(float(iec_a_weighting_db(freq)), abs=tol)


def test_dc_offset_is_ignored():
    x = sine(1000, dbfs_peak=-20.0).astype(np.int32) + 3000
    assert steady_level(x.astype(np.int16)) == pytest.approx(steady_level(sine(1000, dbfs_peak=-20.0)), abs=0.1)


def test_calibration_offset_adds():
    x = sine(1000, dbfs_peak=-30.0)
    assert steady_level(x, cal=120.0) - steady_level(x, cal=0.0) == pytest.approx(120.0, abs=0.01)


def test_one_second_level_is_energy_average():
    m = noisecore.Meter()
    quiet = sine(1000, dbfs_peak=-40.0, seconds=0.5)
    loud = sine(1000, dbfs_peak=-20.0, seconds=0.5)
    m.process(np.concatenate([sine(1000, -40.0, 1.0), quiet, loud]))
    # half the second at -43 dB RMS and half at -23 dB RMS
    expected = 10 * np.log10(0.5 * 10 ** (-4.301) + 0.5 * 10 ** (-2.301))
    assert m.one_second == pytest.approx(expected, abs=0.3)


def test_interval_leq_and_max():
    m = noisecore.Meter(cal_offset_db=100.0)
    m.process(sine(1000, -40.0, 2.0))
    m.interval()  # discard settling
    m.process(np.concatenate([sine(1000, -40.0, 30.0), sine(1000, -30.0, 30.0)]))
    leq, lmax, n = m.interval()
    expected = 10 * np.log10(0.5 * 10 ** ((100 - 43.01) / 10) + 0.5 * 10 ** ((100 - 33.01) / 10))
    assert n == 480
    assert leq == pytest.approx(expected, abs=0.2)
    assert lmax == pytest.approx(100 - 33.01, abs=0.3)
    assert m.interval()[2] == 0  # reset after take


def test_silence_hits_floor_not_nan():
    m = noisecore.Meter()
    m.process(np.zeros(FS, dtype=np.int16))
    assert np.isfinite(m.fast) and m.fast <= -119.0


# ---------------- alert ----------------

def run(alert, levels, dt=0.125):
    return [alert.update(l, dt) for l in levels]


def test_zones_and_hysteresis():
    a = noisecore.Alert(busy=45, loud=55, hysteresis=3)
    zones = run(a, [40, 46, 54, 56, 53, 51, 50, 44, 41])
    assert zones == ["QUIET", "BUSY", "BUSY", "LOUD", "LOUD", "BUSY", "BUSY", "BUSY", "QUIET"]


def test_alarm_needs_hold_time_and_releases():
    a = noisecore.Alert(busy=45, loud=55, hysteresis=3, hold_s=5.0, release_s=3.0)
    run(a, [60] * 39)                 # 4.875 s loud: not yet
    assert not a.alarm
    run(a, [60])                      # 5.0 s
    assert a.alarm
    run(a, [40] * 23)                 # 2.875 s quiet: still on
    assert a.alarm
    run(a, [40])                      # 3.0 s quiet
    assert not a.alarm
    assert a.alarm_total_s == pytest.approx(0.125 * 24, abs=1e-3)


def test_short_bursts_do_not_alarm():
    a = noisecore.Alert(hold_s=5.0)
    for _ in range(10):
        run(a, [70] * 16 + [40] * 8)  # 2 s door slams / laughter, then quiet
    assert not a.alarm
