"""The alert JSON the firmware sends must be valid JSON with the agreed fields."""
import ctypes as C
import json
import math
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT.parent / "common" / "edge_alert"


class Alert(C.Structure):
    _fields_ = [("node", C.c_char_p), ("kind", C.c_char_p), ("label", C.c_char_p), ("severity", C.c_int),
                ("seq", C.c_uint32), ("uptime_s", C.c_uint32), ("value", C.c_float), ("unit", C.c_char_p),
                ("msg", C.c_char_p)]


@pytest.fixture(scope="module")
def fmt(tmp_path_factory):
    cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if not cc:
        pytest.skip("no C compiler")
    so = tmp_path_factory.mktemp("lib") / "libedge_alert.so"
    subprocess.run([cc, "-std=c99", "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC", "-I", str(SRC),
                    str(SRC / "edge_alert_fmt.c"), "-o", str(so), "-lm"], check=True)
    lib = C.CDLL(str(so))
    lib.edge_alert_format.argtypes = [C.POINTER(Alert), C.c_char_p, C.c_size_t]
    lib.edge_alert_format.restype = C.c_int

    def run(size=320, **kw):
        a = Alert(**{k: (v.encode() if isinstance(v, str) else v) for k, v in kw.items()})
        buf = C.create_string_buffer(size)
        n = lib.edge_alert_format(C.byref(a), buf, size)
        return n, buf.value.decode()
    return run


def test_round_trip(fmt):
    n, s = fmt(node="sentinel-01", kind="sound", label="scream", severity=3, seq=12, uptime_s=3600,
               value=-14.25, unit="dBFS", msg="hostel B corridor")
    assert n == len(s)
    d = json.loads(s)
    assert d == {"v": 1, "node": "sentinel-01", "kind": "sound", "label": "scream", "sev": 3, "seq": 12,
                 "up": 3600, "val": -14.25, "unit": "dBFS", "msg": "hostel B corridor"}


def test_escaping_and_optional_fields(fmt):
    _, s = fmt(node='a"b\\c', kind="motion", label="animal", severity=9, seq=1, uptime_s=0, value=math.nan,
               msg="line1\nline2\ttab")
    d = json.loads(s)
    assert d["node"] == 'a"b\\c' and d["msg"] == "line1\nline2\ttab"
    assert d["sev"] == 3            # clamped
    assert "val" not in d and "unit" not in d


def test_too_small_buffer_fails_cleanly(fmt):
    n, s = fmt(size=40, node="sentinel-01", kind="sound", label="scream", severity=3, seq=1, uptime_s=1,
               value=1.0, msg="x" * 100)
    assert n == -1 and s == ""
