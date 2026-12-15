"""Screens prompt a controlled retest. Never rank across independent sittings."""
import pytest

from perf.c11 import evidence, revision
from perf.c11.test_evidence import sha, trial


def pilot(label, elapsed):
    spec = revision.spec("mini", "vertex_form", "master-1080p")
    plan, rows = trial(**spec)
    times = iter(elapsed)
    for row in rows:
        writing = row["arm"] == "write-cache"
        row.update(sitting=label, commit=sha(label)[:40], hold=label, quiet_run=label,
                   validated_run="check-"+label, binary=sha(label), parity_ref=sha("signature"+label),
                   committed=522, first_ns=1000 if writing else next(times),
                   files=[dict(committed=522, drained=True, readbacks=0, cache=writing,
                               sources={"rendered": 487, "reused": 35}, package_hash=sha(phase),
                               decoded_sha256=sha(phase+"decoded"), preset_key=sha("preset"),
                               render_epoch=sha(label), keys_sha256=sha(label+phase), codec="hevc")
                          for phase in ("first", "edit")])
    return plan, rows


def test_regression_signal_requires_separation_and_preserves_the_full_spread():
    from perf.c11 import screen
    base = pilot("a", [102, 100, 105, 99])
    for elapsed, signal in [([106, 108, 112, 109], "slower: remeasure"),
                            ([105, 108, 112, 109], "overlap"),
                            ([85, 91, 97, 98], "faster: remeasure")]:
        head = pilot("b", elapsed)
        r = screen.compare(base, head)
        assert r["signal"] == signal and "speedup" not in r
        assert r["change_range_ns"] == [min(elapsed)-105, max(elapsed)-99]
        assert r["head"]["elapsed_ns"] == elapsed
        assert r["head"]["fps"] == 4*522*1e9/sum(elapsed)
        assert r["base"]["observations_sha256"] == evidence.digest(base[1])


def test_no_regression_claim_after_a_host_or_picture_change_or_a_gap():
    from perf.c11 import screen
    base = pilot("a", [100]*4)
    with pytest.raises(ValueError):
        screen.compare(base, base)
    for change in (dict(device="other"), dict(driver="other"), dict(boot="other"),
                   dict(validated_run=""), dict(alone=False), dict(quiet_run="unrelated")):
        head = pilot("b", [200]*4)
        for r in head[1]:
            r.update(change)
        with pytest.raises(ValueError):
            screen.compare(base, head)
    head = pilot("b", [200]*4)
    with pytest.raises(ValueError):
        screen.compare(base, (head[0], head[1][:-1]))
    head[1][0]["files"][0]["decoded_sha256"] = sha("drift")
    with pytest.raises(ValueError):
        screen.compare(base, head)
