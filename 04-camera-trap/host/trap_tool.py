#!/usr/bin/env python3
"""PC tools for the camera trap, running the firmware's own C motion trigger.

  python host/trap_tool.py video night_clip.mp4 [--out annotated.mp4]   # replay any video through the trigger
  python host/trap_tool.py demo --out docs/demo_strip.png               # synthetic scene, quick visual check
  python host/trap_tool.py sheet sdcard/trap --out sheet.jpg            # contact sheet of the SD-card photos
"""
from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np

import motioncore
import scenes

GW, GH = 96, 54
COLORS = {"idle": (80, 200, 80), "candidate": (40, 210, 250), "trigger": (40, 40, 230), "cooldown": (30, 140, 250),
          "lighting": (220, 200, 40)}


def luma_grid(bgr: np.ndarray) -> np.ndarray:
    import cv2

    y = cv2.cvtColor(bgr, cv2.COLOR_BGR2GRAY)
    return cv2.resize(y, (GW, GH), interpolation=cv2.INTER_AREA)


def draw(bgr, r):
    import cv2

    h, w = bgr.shape[:2]
    if r["area"]:
        x0, y0, x1, y1 = r["bbox"]
        p0 = (int(x0 * w / GW), int(y0 * h / GH))
        p1 = (int((x1 + 1) * w / GW), int((y1 + 1) * h / GH))
        cv2.rectangle(bgr, p0, p1, COLORS[r["state"]], max(2, w // 300))
    cv2.putText(bgr, f"{r['state']}  changed {100 * r['changed']:.1f}%", (10, 30), cv2.FONT_HERSHEY_SIMPLEX,
                max(0.6, w / 1200), COLORS[r["state"]], 2)
    return bgr


def cmd_video(a):
    import cv2

    cap = cv2.VideoCapture(a.video)
    if not cap.isOpened():
        raise SystemExit(f"cannot open {a.video}")
    fps = cap.get(cv2.CAP_PROP_FPS) or 25
    det = motioncore.Detector(GW, GH)
    writer = None
    i = 0
    while True:
        ok, frame = cap.read()
        if not ok:
            break
        r = det.process(luma_grid(frame))
        if r["state"] == "trigger":
            print(f"trigger at frame {i} ({i / fps:.1f} s), box {r['bbox']}, area {r['area']}")
        if a.out:
            if writer is None:
                writer = cv2.VideoWriter(a.out, cv2.VideoWriter_fourcc(*"mp4v"), fps, frame.shape[1::-1])
            writer.write(draw(frame, r))
        i += 1
    if writer:
        writer.release()
        print(f"wrote {a.out}")
    print(f"{i} frames analysed")


def cmd_demo(a):
    import cv2

    seq = scenes.light_switch(n=12, at=6) + scenes.animal_crossing(n=40, start=8, speed=2.0)
    det = motioncore.Detector(scenes.W, scenes.H)
    res = det.run(seq)
    picks = [3, 6, 22, 24, 30, 40, 50, 51]
    tiles = []
    for k in picks:
        g = cv2.resize(seq[k], (scenes.W * 4, scenes.H * 4), interpolation=cv2.INTER_NEAREST)
        bgr = draw(cv2.cvtColor(g, cv2.COLOR_GRAY2BGR), res[k])
        cv2.putText(bgr, f"frame {k}", (10, bgr.shape[0] - 10), cv2.FONT_HERSHEY_SIMPLEX, 0.5, (255, 255, 255), 1)
        tiles.append(bgr)
    rows = [np.hstack(tiles[i:i + 4]) for i in range(0, len(tiles), 4)]
    cv2.imwrite(a.out, np.vstack(rows))
    print(f"states: {[r['state'] for r in res]}")
    print(f"wrote {a.out}")


def cmd_sheet(a):
    import cv2

    files = sorted(Path(a.folder).glob("*.jpg"))[: a.max]
    if not files:
        raise SystemExit("no JPEGs found")
    tiles = []
    for f in files:
        img = cv2.imread(str(f))
        img = cv2.resize(img, (320, 180))
        cv2.putText(img, f.name, (6, 172), cv2.FONT_HERSHEY_SIMPLEX, 0.45, (255, 255, 255), 1)
        tiles.append(img)
    while len(tiles) % 4:
        tiles.append(np.zeros_like(tiles[0]))
    cv2.imwrite(a.out, np.vstack([np.hstack(tiles[i:i + 4]) for i in range(0, len(tiles), 4)]))
    print(f"{len(files)} photos -> {a.out}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    v = sub.add_parser("video")
    v.add_argument("video")
    v.add_argument("--out")
    v.set_defaults(fn=cmd_video)
    d = sub.add_parser("demo")
    d.add_argument("--out", default="demo_strip.png")
    d.set_defaults(fn=cmd_demo)
    s = sub.add_parser("sheet")
    s.add_argument("folder")
    s.add_argument("--out", default="sheet.jpg")
    s.add_argument("--max", type=int, default=40)
    s.set_defaults(fn=cmd_sheet)
    a = ap.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
