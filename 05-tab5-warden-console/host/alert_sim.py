#!/usr/bin/env python3
"""Pretend to be sentinel and camera-trap nodes: broadcast edge alerts on the LAN so the
Tab5 console (or `--listen` on another PC) can be tested without any hardware.

  python host/alert_sim.py                    # a realistic mix, one alert every few seconds
  python host/alert_sim.py --once scream      # a single alert
  python host/alert_sim.py --listen           # print alerts seen on the LAN (nodes or this script)
"""
from __future__ import annotations

import argparse
import json
import random
import socket
import time

PORT = 47474
SCENARIOS = {
    "scream": dict(node="sentinel-hostel-b", kind="sound", label="scream", sev=3, val=-14.2, unit="dBFS",
                   msg="hostel B, 2nd floor corridor"),
    "glass_break": dict(node="sentinel-lab", kind="sound", label="glass_break", sev=3, val=-11.0, unit="dBFS",
                        msg="chemistry lab"),
    "bang": dict(node="sentinel-hostel-b", kind="sound", label="bang", sev=2, val=-8.5, unit="dBFS",
                 msg="hostel B, 2nd floor corridor"),
    "movement": dict(node="trap-gate-2", kind="motion", label="movement", sev=1, val=2.7, unit="%view",
                     msg="trail behind gate 2"),
}


class Node:
    def __init__(self):
        self.seq = {}
        self.t0 = time.time()

    def alert(self, name: str) -> bytes:
        d = dict(SCENARIOS[name])
        self.seq[d["node"]] = self.seq.get(d["node"], 0) + 1
        msg = {"v": 1, "node": d["node"], "kind": d["kind"], "label": d["label"], "sev": d["sev"],
               "seq": self.seq[d["node"]], "up": int(time.time() - self.t0), "val": d["val"], "unit": d["unit"],
               "msg": d["msg"]}
        return json.dumps(msg, separators=(",", ":")).encode()


def send(sock, payload: bytes, addr: str):
    for _ in range(3):  # like the firmware: three copies, the console drops duplicates
        sock.sendto(payload, (addr, PORT))
        time.sleep(0.08)
    print(payload.decode())


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--once", choices=SCENARIOS)
    ap.add_argument("--addr", default="255.255.255.255", help="destination (default: LAN broadcast)")
    ap.add_argument("--period", type=float, default=6.0)
    ap.add_argument("--listen", action="store_true")
    a = ap.parse_args()
    if a.listen:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        s.bind(("", PORT))
        print(f"listening on UDP {PORT}")
        while True:
            data, src = s.recvfrom(1024)
            print(src[0], data.decode(errors="replace"))
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    node = Node()
    if a.once:
        send(sock, node.alert(a.once), a.addr)
        return
    weights = {"movement": 5, "bang": 2, "glass_break": 1, "scream": 1}
    while True:
        send(sock, node.alert(random.choices(list(weights), weights=list(weights.values()))[0]), a.addr)
        time.sleep(a.period)


if __name__ == "__main__":
    main()
