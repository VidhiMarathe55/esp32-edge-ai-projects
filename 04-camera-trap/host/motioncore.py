"""ctypes wrapper around the firmware's motion_core.c, compiled for the PC on first use."""
from __future__ import annotations

import ctypes as C
import os
import shutil
import subprocess
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
CORE_DIR = ROOT / "firmware" / "components" / "motion_core"
BUILD_DIR = Path(__file__).resolve().parent / "build"
LIB = BUILD_DIR / ("motion_core.dll" if os.name == "nt" else "libmotion_core.so")
STATES = ("idle", "candidate", "trigger", "cooldown", "lighting")


class McConfig(C.Structure):
    _fields_ = [("diff_threshold", C.c_uint8), ("min_area_frac", C.c_float), ("global_change_frac", C.c_float),
                ("confirm_k", C.c_int), ("confirm_n", C.c_int), ("min_travel", C.c_float),
                ("learn_rate", C.c_float), ("learn_rate_motion", C.c_float), ("cooldown_frames", C.c_int)]


class McResult(C.Structure):
    _fields_ = [("state", C.c_int), ("blob_area", C.c_int), ("bx0", C.c_int), ("by0", C.c_int), ("bx1", C.c_int),
                ("by1", C.c_int), ("cx", C.c_float), ("cy", C.c_float), ("changed_frac", C.c_float),
                ("mean_luma", C.c_float), ("brightness_shift", C.c_int)]


def build(force: bool = False) -> Path:
    srcs = [CORE_DIR / "motion_core.c", CORE_DIR / "motion_core.h"]
    if LIB.exists() and not force and all(LIB.stat().st_mtime >= s.stat().st_mtime for s in srcs):
        return LIB
    cc = os.environ.get("CC") or shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if not cc:
        raise RuntimeError("no C compiler found (set CC)")
    BUILD_DIR.mkdir(exist_ok=True)
    subprocess.run([cc, "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC", "-I", str(CORE_DIR),
                    str(CORE_DIR / "motion_core.c"), "-o", str(LIB), "-lm"], check=True)
    return LIB


_lib = None


def lib():
    global _lib
    if _lib is None:
        _lib = C.CDLL(str(build()))
        _lib.mc_detector_size.restype = C.c_size_t
        _lib.mc_default_config.argtypes = [C.POINTER(McConfig)]
        _lib.mc_init.argtypes = [C.c_void_p, C.c_int, C.c_int, C.POINTER(McConfig)]
        _lib.mc_init.restype = C.c_bool
        _lib.mc_process.argtypes = [C.c_void_p, C.POINTER(C.c_uint8), C.POINTER(McResult)]
        _lib.mc_rgb565_to_grid.argtypes = [C.POINTER(C.c_uint16), C.c_int, C.c_int, C.c_int,
                                           C.POINTER(C.c_uint8), C.c_int, C.c_int]
    return _lib


def default_config() -> McConfig:
    cfg = McConfig()
    lib().mc_default_config(C.byref(cfg))
    return cfg


class Detector:
    def __init__(self, w: int, h: int, config: McConfig | None = None):
        self.w, self.h = w, h
        self.config = config or default_config()
        self._state = C.create_string_buffer(lib().mc_detector_size())
        if not lib().mc_init(self._state, w, h, C.byref(self.config)):
            raise ValueError("grid too large")

    def process(self, luma: np.ndarray) -> dict:
        g = np.ascontiguousarray(luma, dtype=np.uint8)
        assert g.shape == (self.h, self.w)
        r = McResult()
        lib().mc_process(self._state, g.ctypes.data_as(C.POINTER(C.c_uint8)), C.byref(r))
        return {"state": STATES[r.state], "area": r.blob_area, "bbox": (r.bx0, r.by0, r.bx1, r.by1),
                "centroid": (r.cx, r.cy), "changed": r.changed_frac, "mean": r.mean_luma,
                "shift": r.brightness_shift}

    def run(self, frames) -> list[dict]:
        return [self.process(f) for f in frames]


def rgb565_to_grid(rgb565: np.ndarray, gw: int, gh: int) -> np.ndarray:
    h, w = rgb565.shape
    src = np.ascontiguousarray(rgb565, dtype=np.uint16)
    out = np.zeros((gh, gw), dtype=np.uint8)
    lib().mc_rgb565_to_grid(src.ctypes.data_as(C.POINTER(C.c_uint16)), w, h, w,
                            out.ctypes.data_as(C.POINTER(C.c_uint8)), gw, gh)
    return out
