"""Checks that the C report formatter and the Python parser agree.

Builds firmware/main/report.c for the PC with the system C compiler, runs it,
and parses its output.
"""
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(HERE.parent))
import parse_report  # noqa: E402


@pytest.fixture(scope="module")
def host_output(tmp_path_factory):
    cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if not cc:
        pytest.skip("no C compiler")
    exe = tmp_path_factory.mktemp("bin") / "report_host"
    subprocess.run([cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "firmware/main"),
                    str(ROOT / "firmware/main/report.c"), str(HERE / "report_host_main.c"), "-o", str(exe)],
                   check=True)
    return subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout


def test_round_trip(host_output):
    rep = parse_report.parse(host_output)
    assert [i.name for i in rep.items] == ["psram", "mic", "sd_mount", "lcd"]
    assert [i.status for i in rep.items] == ["PASS", "FAIL", "SKIP", "INFO"]
    assert rep.summary == {"pass": 1, "fail": 1, "skip": 1, "info": 1}
    assert rep.consistent
    assert not rep.ok


def test_commas_and_newlines_are_escaped(host_output):
    rep = parse_report.parse(host_output)
    sd = next(i for i in rep.items if i.name == "sd_mount")
    assert sd.detail == "detail; with commas; and newline"


def test_last_run_wins_and_ansi_is_ignored():
    log = (
        "SELFTEST,a,FAIL,x,y\nSELFTEST_SUMMARY,pass=0,fail=1,skip=0,info=0\n"
        "\x1b[0;32mSELFTEST,a,PASS,1,ok\x1b[0m\nSELFTEST_SUMMARY,pass=1,fail=0,skip=0,info=0\n"
    )
    rep = parse_report.parse(log)
    assert rep.ok and rep.consistent and rep.items[0].value == "1"


def test_interrupted_run_has_no_summary():
    rep = parse_report.parse("SELFTEST,mic,PASS,1,ok\n")
    assert rep.items and rep.summary is None and not rep.consistent


def test_cli_exit_codes(tmp_path):
    good = tmp_path / "good.log"
    good.write_text("SELFTEST,a,PASS,1,ok\nSELFTEST_SUMMARY,pass=1,fail=0,skip=0,info=0\n")
    bad = tmp_path / "bad.log"
    bad.write_text("SELFTEST,a,FAIL,1,no\nSELFTEST_SUMMARY,pass=0,fail=1,skip=0,info=0\n")
    empty = tmp_path / "empty.log"
    empty.write_text("nothing here\n")
    assert parse_report.main([str(good)]) == 0
    assert parse_report.main([str(bad), "--json"]) == 1
    assert parse_report.main([str(empty)]) == 1
