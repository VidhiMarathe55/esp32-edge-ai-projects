"""Tests for the console's alert parser/store, including a round trip through the nodes' C formatter."""
import json
import random
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import alertstore  # noqa: E402

A = dict(v=1, node="sentinel-01", kind="sound", label="scream", sev=3, seq=7, up=100, val=-14.25, unit="dBFS",
         msg="hostel B")


def js(**over):
    d = dict(A)
    d.update(over)
    return json.dumps({k: v for k, v in d.items() if v is not None})


# ---------------- parser ----------------

def test_round_trip_with_node_formatter():
    s = alertstore.format_alert(node="trap-gate-2", kind="motion", label="movement", severity=1, seq=42,
                                uptime_s=3600, value=2.5, unit="%view", msg='trail "behind" gate\\2\n')
    ok, ver, a = alertstore.parse(s)
    assert ok and ver == 1
    assert a == {"node": "trap-gate-2", "kind": "motion", "label": "movement", "sev": 1, "seq": 42, "up": 3600,
                 "val": 2.5, "unit": "%view", "msg": 'trail "behind" gate\\2\n'}


def test_unknown_and_nested_fields_are_skipped():
    s = js()[:-1] + ',"extra":{"a":[1,2,{"b":null}],"c":"x"},"flag":true}'
    ok, _, a = alertstore.parse(s)
    assert ok and a["label"] == "scream" and a["val"] == pytest.approx(-14.25)


def test_unicode_escapes_become_ascii_placeholders():
    ok, _, a = alertstore.parse(js(msg="caf\u00e9 \u0041"))
    assert ok and a["msg"] == "caf? A"


def test_long_strings_are_truncated_safely():
    ok, _, a = alertstore.parse(js(msg="x" * 500, node="n" * 100))
    assert ok and len(a["msg"]) == alertstore.AS_MSG - 1 and len(a["node"]) == alertstore.AS_STR - 1


def test_severity_is_clamped():
    assert alertstore.parse(js(sev=9))[2]["sev"] == 3
    assert alertstore.parse(js(sev=-2))[2]["sev"] == 0


@pytest.mark.parametrize("bad", ["", "{", "[1,2]", '{"node":"a",}', '{"node":"a" "label":"b"}', js() + "garbage",
                                 js()[:-5], '{"node":"a","label":"b","sev":"high"}', '{"label":"no node"}'])
def test_malformed_input_is_rejected(bad):
    assert alertstore.parse(bad)[0] is False


def test_random_bytes_never_crash():
    rng = random.Random(0)
    base = js().encode()
    for _ in range(3000):
        b = bytearray(base)
        for _ in range(rng.randint(1, 6)):
            b[rng.randrange(len(b))] = rng.randrange(256)
        alertstore.parse(bytes(b[: rng.randrange(len(b) + 1)]))


# ---------------- store ----------------

def test_udp_copies_are_deduplicated():
    st = alertstore.AlertStore()
    assert [st.ingest(js(), 10) for _ in range(3)] == ["added", "duplicate", "duplicate"]
    assert len(st.alerts()) == 1 and st.s.duplicates == 2


def test_node_reboot_restarts_sequence():
    st = alertstore.AlertStore()
    st.ingest(js(seq=1, up=5000), 10)
    assert st.ingest(js(seq=1, up=3), 20) == "added"   # uptime went down: the node restarted


def test_wrong_version_is_rejected():
    st = alertstore.AlertStore()
    assert st.ingest(js(v=2), 1) == "bad_version" and st.ingest("nope", 1) == "bad_json"
    assert st.s.rejected == 2 and st.alerts() == []


def test_newest_first_and_ring_overflow():
    st = alertstore.AlertStore()
    for i in range(45):
        st.ingest(js(seq=i, up=i), i)
    al = st.alerts()
    assert len(al) == alertstore.AS_MAX_ALERTS
    assert [a["seq"] for a in al[:3]] == [44, 43, 42] and al[-1]["seq"] == 5


def test_ack_and_worst_unacked():
    st = alertstore.AlertStore()
    st.ingest(js(seq=1, sev=1, label="movement"), 1)
    st.ingest(js(seq=2, sev=3), 2)
    st.ingest(js(seq=3, sev=2, label="bang"), 3)
    assert st.worst_unacked() == 3 and st.unacked(2) == 2
    scream = next(a for a in st.alerts() if a["sev"] == 3)
    assert st.ack(scream["id"]) and st.worst_unacked() == 2
    assert not st.ack(9999)
    assert st.ack_all() == 2 and st.worst_unacked() == -1


def test_heartbeat_updates_node_only():
    st = alertstore.AlertStore()
    assert st.ingest(js(kind="heartbeat", label=None, node="trap-1"), 50) == "heartbeat"
    assert st.alerts() == []
    n = st.nodes(now_s=100, window_s=120)
    assert n[0]["name"] == "trap-1" and n[0]["online"]
    assert not st.nodes(now_s=500, window_s=120)[0]["online"]


def test_node_table_replaces_the_least_recent():
    st = alertstore.AlertStore()
    for i in range(alertstore.AS_MAX_NODES + 3):
        st.ingest(js(node=f"n{i}", seq=1), 100 + i)
    names = {n["name"] for n in st.nodes(200)}
    assert len(names) == alertstore.AS_MAX_NODES
    assert "n0" not in names and f"n{alertstore.AS_MAX_NODES + 2}" in names
