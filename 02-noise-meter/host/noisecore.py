"""ctypes wrapper around the firmware's noise_core.c, built for the PC on first use.

This lets the PC tools and tests run exactly the C code that runs on the board.
"""
from __future__ import annotations

import ctypes as C
import os
import shutil
import subprocess
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
CORE_DIR = ROOT / "firmware" / "components" / "noise_core"
BUILD_DIR = Path(__file__).resolve().parent / "build"
LIB = BUILD_DIR / ("noise_core.dll" if os.name == "nt" else "libnoise_core.so")

N_BIQUADS = 3
SLOW_BLOCKS = 8
SAMPLE_RATE = 48000
BLOCK_SAMPLES = SAMPLE_RATE // 8


class NoiseMeter(C.Structure):
    _fields_ = [
        ("cal_offset_db", C.c_float),
        ("z1", C.c_float * N_BIQUADS), ("z2", C.c_float * N_BIQUADS),
        ("dc_x1", C.c_float), ("dc_y1", C.c_float),
        ("block_sum", C.c_double), ("block_n", C.c_uint32),
        ("recent", C.c_double * SLOW_BLOCKS), ("recent_count", C.c_uint32), ("recent_pos", C.c_uint32),
        ("interval_sum", C.c_double), ("interval_blocks", C.c_uint32), ("interval_max", C.c_double),
        ("last_block_db", C.c_float),
    ]


class NoiseAlert(C.Structure):
    _fields_ = [
        ("busy_db", C.c_float), ("loud_db", C.c_float), ("hysteresis_db", C.c_float),
        ("hold_s", C.c_float), ("release_s", C.c_float),
        ("zone", C.c_int), ("alarm", C.c_bool),
        ("loud_time_s", C.c_float), ("quiet_time_s", C.c_float), ("alarm_total_s", C.c_float),
    ]


def build(force: bool = False) -> Path:
    sources = [CORE_DIR / "noise_core.c", CORE_DIR / "noise_core.h"]
    if LIB.exists() and not force and all(LIB.stat().st_mtime >= s.stat().st_mtime for s in sources):
        return LIB
    cc = os.environ.get("CC") or shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if not cc:
        raise RuntimeError("no C compiler found (set CC)")
    BUILD_DIR.mkdir(exist_ok=True)
    subprocess.run([cc, "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC",
                    "-I", str(CORE_DIR), str(CORE_DIR / "noise_core.c"), "-o", str(LIB), "-lm"], check=True)
    return LIB


_lib = None


def lib():
    global _lib
    if _lib is None:
        _lib = C.CDLL(str(build()))
        _lib.nm_init.argtypes = [C.POINTER(NoiseMeter), C.c_float]
        _lib.nm_process.argtypes = [C.POINTER(NoiseMeter), C.POINTER(C.c_int16), C.c_size_t]
        _lib.nm_process.restype = C.c_int
        _lib.nm_level_fast.argtypes = [C.POINTER(NoiseMeter)]
        _lib.nm_level_fast.restype = C.c_float
        _lib.nm_level_1s.argtypes = [C.POINTER(NoiseMeter)]
        _lib.nm_level_1s.restype = C.c_float
        _lib.nm_interval_take.argtypes = [C.POINTER(NoiseMeter), C.POINTER(C.c_float), C.POINTER(C.c_float)]
        _lib.nm_interval_take.restype = C.c_uint32
        _lib.na_init.argtypes = [C.POINTER(NoiseAlert)] + [C.c_float] * 5
        _lib.na_update.argtypes = [C.POINTER(NoiseAlert), C.c_float, C.c_float]
        _lib.na_update.restype = C.c_int
    return _lib


class Meter:
    """Pythonic wrapper: feed int16 numpy arrays, read levels."""

    def __init__(self, cal_offset_db: float = 0.0):
        self._m = NoiseMeter()
        lib().nm_init(C.byref(self._m), cal_offset_db)

    def process(self, samples: np.ndarray) -> int:
        x = np.ascontiguousarray(samples, dtype=np.int16)
        return lib().nm_process(C.byref(self._m), x.ctypes.data_as(C.POINTER(C.c_int16)), x.size)

    def process_blocks(self, samples: np.ndarray) -> list[float]:
        """Process and return the 125 ms LAeq of every completed block."""
        out = []
        x = np.ascontiguousarray(samples, dtype=np.int16)
        for start in range(0, x.size, BLOCK_SAMPLES):
            if self.process(x[start:start + BLOCK_SAMPLES]):
                out.append(self.fast)
        return out

    @property
    def fast(self) -> float:
        return lib().nm_level_fast(C.byref(self._m))

    @property
    def one_second(self) -> float:
        return lib().nm_level_1s(C.byref(self._m))

    def interval(self) -> tuple[float, float, int]:
        leq, lmax = C.c_float(), C.c_float()
        n = lib().nm_interval_take(C.byref(self._m), C.byref(leq), C.byref(lmax))
        return leq.value, lmax.value, n


class Alert:
    ZONES = ("QUIET", "BUSY", "LOUD")

    def __init__(self, busy=45.0, loud=55.0, hysteresis=3.0, hold_s=5.0, release_s=3.0):
        self._a = NoiseAlert()
        lib().na_init(C.byref(self._a), busy, loud, hysteresis, hold_s, release_s)

    def update(self, level_db: float, dt_s: float) -> str:
        return self.ZONES[lib().na_update(C.byref(self._a), level_db, dt_s)]

    @property
    def alarm(self) -> bool:
        return bool(self._a.alarm)

    @property
    def alarm_total_s(self) -> float:
        return self._a.alarm_total_s
