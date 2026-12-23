#!/usr/bin/env python3
"""Parse the bring-up report from the ESP32-P4X-EYE serial log.

Usage:
    idf.py -p /dev/ttyACM0 monitor | tee bringup.log
    python host/parse_report.py bringup.log            # pretty table
    python host/parse_report.py bringup.log --json     # JSON for scripts / CI

Exit code is 1 if any check failed or no report was found, else 0.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from dataclasses import dataclass, asdict

STATUSES = ("PASS", "FAIL", "SKIP", "INFO")
LINE_RE = re.compile(r"SELFTEST,([^,]*),(PASS|FAIL|SKIP|INFO),([^,]*),(.*)$")
SUMMARY_RE = re.compile(r"SELFTEST_SUMMARY,pass=(\d+),fail=(\d+),skip=(\d+),info=(\d+)")
ANSI_RE = re.compile(r"\x1b\[[0-9;]*m")


@dataclass
class Item:
    name: str
    status: str
    value: str
    detail: str


@dataclass
class Report:
    items: list[Item]
    summary: dict[str, int] | None

    @property
    def counts(self) -> dict[str, int]:
        return {s.lower(): sum(1 for i in self.items if i.status == s) for s in STATUSES}

    @property
    def consistent(self) -> bool:
        return self.summary is not None and self.summary == self.counts

    @property
    def ok(self) -> bool:
        return bool(self.items) and self.counts["fail"] == 0


def parse(text: str) -> Report:
    """Return the last complete report in `text` (a log may hold several runs)."""
    items: list[Item] = []
    last = Report(items=[], summary=None)
    for raw in text.splitlines():
        line = ANSI_RE.sub("", raw).strip()
        m = LINE_RE.search(line)
        if m:
            items.append(Item(*[g.strip() for g in m.groups()]))
            continue
        s = SUMMARY_RE.search(line)
        if s:
            summary = dict(zip(("pass", "fail", "skip", "info"), map(int, s.groups())))
            last = Report(items=items, summary=summary)
            items = []
    if items and not last.items:
        last = Report(items=items, summary=None)  # run cut short before the summary
    return last


def table(report: Report) -> str:
    rows = [("CHECK", "RESULT", "VALUE", "DETAIL")] + [(i.name, i.status, i.value, i.detail) for i in report.items]
    widths = [max(len(r[c]) for r in rows) for c in range(3)]
    out = []
    for r in rows:
        out.append("  ".join(r[c].ljust(widths[c]) for c in range(3)) + "  " + r[3])
    c = report.counts
    out.append(f"\n{c['pass']} pass, {c['fail']} fail, {c['skip']} skip, {c['info']} info")
    if report.summary is None:
        out.append("warning: no SELFTEST_SUMMARY line (run interrupted?)")
    elif not report.consistent:
        out.append(f"warning: summary {report.summary} does not match lines {c}")
    return "\n".join(out)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("log", help="serial log file, or - for stdin")
    ap.add_argument("--json", action="store_true", help="print JSON instead of a table")
    args = ap.parse_args(argv)
    text = sys.stdin.read() if args.log == "-" else open(args.log, encoding="utf-8", errors="replace").read()
    report = parse(text)
    if not report.items:
        print("no SELFTEST lines found", file=sys.stderr)
        return 1
    if args.json:
        print(json.dumps({"items": [asdict(i) for i in report.items], "summary": report.summary,
                          "ok": report.ok}, indent=2))
    else:
        print(table(report))
    return 0 if report.ok else 1


if __name__ == "__main__":
    sys.exit(main())
