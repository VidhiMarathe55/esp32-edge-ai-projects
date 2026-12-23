"""ctypes wrapper around the console's alert_store.c (and the nodes' edge_alert_fmt.c), built for the PC."""
from __future__ import annotations

import ctypes as C
import os
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
STORE_DIR = ROOT / "firmware" / "components" / "alert_store"
ALERT_DIR = ROOT.parent / "common" / "edge_alert"
BUILD_DIR = Path(__file__).resolve().parent / "build"
LIB = BUILD_DIR / ("alert_store.dll" if os.name == "nt" else "libalert_store.so")

AS_MAX_ALERTS, AS_MAX_NODES, AS_STR, AS_MSG = 40, 16, 32, 64
RESULTS = ("added", "duplicate", "heartbeat", "bad_json", "bad_version")


class Alert(C.Structure):
    _fields_ = [("node", C.c_char * AS_STR), ("kind", C.c_char * AS_STR), ("label", C.c_char * AS_STR),
                ("unit", C.c_char * AS_STR), ("msg", C.c_char * AS_MSG), ("severity", C.c_int),
                ("seq", C.c_uint32), ("node_uptime_s", C.c_uint32), ("value", C.c_float), ("has_value", C.c_bool)]


class Entry(C.Structure):
    _fields_ = [("a", Alert), ("received_s", C.c_uint32), ("acked", C.c_bool), ("id", C.c_uint32)]


class Node(C.Structure):
    _fields_ = [("name", C.c_char * AS_STR), ("last_heard_s", C.c_uint32), ("last_seq", C.c_uint32),
                ("alerts", C.c_uint32), ("node_uptime_s", C.c_uint32)]


class Store(C.Structure):
    _fields_ = [("entries", Entry * AS_MAX_ALERTS), ("count", C.c_int), ("head", C.c_int),
                ("nodes", Node * AS_MAX_NODES), ("n_nodes", C.c_int), ("next_id", C.c_uint32),
                ("duplicates", C.c_uint32), ("rejected", C.c_uint32)]


class EdgeAlert(C.Structure):
    _fields_ = [("node", C.c_char_p), ("kind", C.c_char_p), ("label", C.c_char_p), ("severity", C.c_int),
                ("seq", C.c_uint32), ("uptime_s", C.c_uint32), ("value", C.c_float), ("unit", C.c_char_p),
                ("msg", C.c_char_p)]


def build(force: bool = False) -> Path:
    srcs = [STORE_DIR / "alert_store.c", STORE_DIR / "alert_store.h", ALERT_DIR / "edge_alert_fmt.c"]
    if LIB.exists() and not force and all(LIB.stat().st_mtime >= s.stat().st_mtime for s in srcs):
        return LIB
    cc = os.environ.get("CC") or shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if not cc:
        raise RuntimeError("no C compiler found (set CC)")
    BUILD_DIR.mkdir(exist_ok=True)
    subprocess.run([cc, "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC", "-I", str(STORE_DIR),
                    "-I", str(ALERT_DIR), str(STORE_DIR / "alert_store.c"), str(ALERT_DIR / "edge_alert_fmt.c"),
                    "-o", str(LIB), "-lm"], check=True)
    return LIB


_lib = None


def lib():
    global _lib
    if _lib is None:
        _lib = C.CDLL(str(build()))
        _lib.as_store_size.restype = C.c_size_t
        _lib.as_init.argtypes = [C.POINTER(Store)]
        _lib.as_ingest.argtypes = [C.POINTER(Store), C.c_char_p, C.c_size_t, C.c_uint32]
        _lib.as_ingest.restype = C.c_int
        _lib.as_parse.argtypes = [C.c_char_p, C.c_size_t, C.POINTER(Alert), C.POINTER(C.c_int)]
        _lib.as_parse.restype = C.c_bool
        _lib.as_get.argtypes = [C.POINTER(Store), C.c_int]
        _lib.as_get.restype = C.POINTER(Entry)
        _lib.as_ack.argtypes = [C.POINTER(Store), C.c_uint32]
        _lib.as_ack.restype = C.c_bool
        _lib.as_ack_all.argtypes = [C.POINTER(Store)]
        _lib.as_unacked.argtypes = [C.POINTER(Store), C.c_int]
        _lib.as_worst_unacked.argtypes = [C.POINTER(Store)]
        _lib.as_node_online.argtypes = [C.POINTER(Node), C.c_uint32, C.c_uint32]
        _lib.as_node_online.restype = C.c_bool
        _lib.edge_alert_format.argtypes = [C.POINTER(EdgeAlert), C.c_char_p, C.c_size_t]
        _lib.edge_alert_format.restype = C.c_int
        assert _lib.as_store_size() == C.sizeof(Store), "Store layout out of sync with alert_store.h"
    return _lib


def _d(b: bytes) -> str:
    return b.decode(errors="replace")


def entry_dict(e: Entry) -> dict:
    a = e.a
    return {"id": e.id, "acked": e.acked, "received_s": e.received_s, "node": _d(a.node), "kind": _d(a.kind),
            "label": _d(a.label), "sev": a.severity, "seq": a.seq, "up": a.node_uptime_s,
            "val": a.value if a.has_value else None, "unit": _d(a.unit), "msg": _d(a.msg)}


class AlertStore:
    def __init__(self):
        self.s = Store()
        lib().as_init(C.byref(self.s))

    def ingest(self, data: bytes | str, now_s: int) -> str:
        b = data.encode() if isinstance(data, str) else data
        return RESULTS[lib().as_ingest(C.byref(self.s), b, len(b), now_s)]

    def alerts(self) -> list[dict]:
        out = []
        for i in range(self.s.count):
            out.append(entry_dict(lib().as_get(C.byref(self.s), i).contents))
        return out

    def ack(self, alert_id: int) -> bool:
        return lib().as_ack(C.byref(self.s), alert_id)

    def ack_all(self) -> int:
        return lib().as_ack_all(C.byref(self.s))

    def unacked(self, min_sev: int = 0) -> int:
        return lib().as_unacked(C.byref(self.s), min_sev)

    def worst_unacked(self) -> int:
        return lib().as_worst_unacked(C.byref(self.s))

    def nodes(self, now_s: int, window_s: int = 120) -> list[dict]:
        return [{"name": _d(n.name), "last_heard_s": n.last_heard_s, "alerts": n.alerts,
                 "online": lib().as_node_online(C.byref(n), now_s, window_s)}
                for n in self.s.nodes[: self.s.n_nodes]]


def parse(data: bytes | str):
    b = data.encode() if isinstance(data, str) else data
    a, v = Alert(), C.c_int()
    ok = lib().as_parse(b, len(b), C.byref(a), C.byref(v))
    return (ok, v.value, {"node": _d(a.node), "kind": _d(a.kind), "label": _d(a.label), "sev": a.severity,
                          "seq": a.seq, "up": a.node_uptime_s, "val": a.value if a.has_value else None,
                          "unit": _d(a.unit), "msg": _d(a.msg)})


def format_alert(**kw) -> str:
    """Formats with the nodes' C formatter (common/edge_alert)."""
    ea = EdgeAlert(**{k: (v.encode() if isinstance(v, str) else v) for k, v in kw.items()})
    buf = C.create_string_buffer(320)
    n = lib().edge_alert_format(C.byref(ea), buf, 320)
    assert n > 0
    return buf.value.decode()
