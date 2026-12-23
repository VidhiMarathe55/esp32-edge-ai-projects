"""ctypes wrapper around the firmware's sentinel_dsp.c, compiled for the PC on first use.

    from sentinel import Detector
    events = Detector().run(int16_samples_16k)
"""
from __future__ import annotations

import ctypes as C
import os
import shutil
import subprocess
from dataclasses import dataclass
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
CORE_DIR = ROOT / "firmware" / "components" / "sentinel_dsp"
BUILD_DIR = Path(__file__).resolve().parent / "build"
LIB = BUILD_DIR / ("sentinel_dsp.dll" if os.name == "nt" else "libsentinel_dsp.so")

SAMPLE_RATE = 16000
HOP = 256
BANDS = 16
LABELS = ("none", "other", "scream", "glass_break", "bang")


class SdConfig(C.Structure):
    _fields_ = [(n, C.c_float) for n in (
        "on_db", "off_db", "min_dbfs", "max_event_s",
        "scream_min_s", "scream_min_voiced", "scream_min_f0", "scream_min_rel_db",
        "impulse_max_attack_s", "glass_min_hf", "glass_min_rel_db",
        "bang_max_hf", "bang_min_rel_db", "bang_max_s", "scream_max_tonality")]


class SdEvent(C.Structure):
    _fields_ = [("label", C.c_int)] + [(n, C.c_float) for n in (
        "duration_s", "peak_rel_db", "peak_dbfs", "attack_s", "voiced_frac", "mean_f0_hz",
        "mean_centroid_hz", "mean_flatness", "hf_ratio", "tonality")] + [("start_frame", C.c_uint32)]


class SdFrame(C.Structure):
    _fields_ = [(n, C.c_float) for n in (
        "energy_db", "centroid_hz", "flatness", "hf_ratio", "flux", "periodicity", "f0_hz", "tonality")] + [
        ("bands_db", C.c_float * BANDS)]


EVENT_CB = C.CFUNCTYPE(None, C.POINTER(SdEvent), C.c_void_p)
FRAME_CB = C.CFUNCTYPE(None, C.POINTER(SdFrame), C.c_float, C.c_void_p)


@dataclass
class Event:
    label: str
    start_s: float
    duration_s: float
    peak_rel_db: float
    peak_dbfs: float
    attack_s: float
    voiced_frac: float
    mean_f0_hz: float
    mean_centroid_hz: float
    mean_flatness: float
    hf_ratio: float
    tonality: float


def build(force: bool = False) -> Path:
    srcs = [CORE_DIR / "sentinel_dsp.c", CORE_DIR / "sentinel_dsp.h"]
    if LIB.exists() and not force and all(LIB.stat().st_mtime >= s.stat().st_mtime for s in srcs):
        return LIB
    cc = os.environ.get("CC") or shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if not cc:
        raise RuntimeError("no C compiler found (set CC)")
    BUILD_DIR.mkdir(exist_ok=True)
    subprocess.run([cc, "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC", "-I", str(CORE_DIR),
                    str(CORE_DIR / "sentinel_dsp.c"), "-o", str(LIB), "-lm"], check=True)
    return LIB


_lib = None


def lib():
    global _lib
    if _lib is None:
        _lib = C.CDLL(str(build()))
        _lib.sd_detector_size.restype = C.c_size_t
        _lib.sd_default_config.argtypes = [C.POINTER(SdConfig)]
        _lib.sd_init.argtypes = [C.c_void_p, C.POINTER(SdConfig)]
        _lib.sd_process.argtypes = [C.c_void_p, C.POINTER(C.c_int16), C.c_size_t, EVENT_CB, FRAME_CB, C.c_void_p]
        _lib.sd_process.restype = C.c_int
        _lib.sd_noise_floor_db.argtypes = [C.c_void_p]
        _lib.sd_noise_floor_db.restype = C.c_float
    return _lib


def default_config() -> SdConfig:
    cfg = SdConfig()
    lib().sd_default_config(C.byref(cfg))
    return cfg


class Detector:
    def __init__(self, config: SdConfig | None = None):
        self.config = config or default_config()
        self._state = C.create_string_buffer(lib().sd_detector_size())
        lib().sd_init(self._state, C.byref(self.config))
        self.events: list[Event] = []
        self.frames: list[dict] = []
        self._keep_frames = False

        def on_event(ev_p, _ctx):
            e = ev_p.contents
            self.events.append(Event(LABELS[e.label], e.start_frame * HOP / SAMPLE_RATE, e.duration_s, e.peak_rel_db,
                                     e.peak_dbfs, e.attack_s, e.voiced_frac, e.mean_f0_hz, e.mean_centroid_hz,
                                     e.mean_flatness, e.hf_ratio, e.tonality))

        def on_frame(f_p, floor_db, _ctx):
            if self._keep_frames:
                f = f_p.contents
                self.frames.append({"energy_db": f.energy_db, "floor_db": floor_db, "centroid_hz": f.centroid_hz,
                                    "flatness": f.flatness, "hf_ratio": f.hf_ratio, "flux": f.flux,
                                    "periodicity": f.periodicity, "f0_hz": f.f0_hz, "tonality": f.tonality,
                                    "bands_db": list(f.bands_db)})

        self._ecb = EVENT_CB(on_event)
        self._fcb = FRAME_CB(on_frame)

    def run(self, samples: np.ndarray, keep_frames: bool = False) -> list[Event]:
        self._keep_frames = keep_frames
        x = np.ascontiguousarray(samples, dtype=np.int16)
        lib().sd_process(self._state, x.ctypes.data_as(C.POINTER(C.c_int16)), x.size, self._ecb, self._fcb, None)
        return self.events

    @property
    def floor_db(self) -> float:
        return lib().sd_noise_floor_db(self._state)
