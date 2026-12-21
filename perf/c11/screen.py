"""A historical file-rate alert, not a paired comparison or regression attribution."""
from math import isclose
import re
from statistics import mean

if __package__:
    from . import evidence
else:
    import evidence

require = evidence.require


def _series(plan, rows, *, seeded=False):
    report = evidence.judge(plan, rows)
    require(not report["gaps"], "incomplete or invalid sitting")
    expected = ([("redraw", "seed-redraw"), ("redraw", "seed-read"), ("seed-redraw", "seed-read")]
                if seeded else [("redraw", "write-cache")])
    if seeded and plan["spec"]["cases"][0].get("store_pair"):
        expected = [("redraw", "sync-store"), ("redraw", "async-store"), ("sync-store", "async-store")]
    require([(p["control"], p["candidate"]) for p in report["comparisons"]] == expected,
            "unexpected revision comparisons")
    pair = report["comparisons"][0]
    require(pair["provenance"] == "implementation" and pair["case"]["cache"] == "cold-then-revise"
            and plan["spec"]["mode"] == "same-executable", "expected the paired revision pilot")
    first = rows[0]
    evidence._text(first, "validated_run quiet_run")
    require(first["validated_run"] != first["quiet_run"] and all(
        r["hold"] == r["quiet_run"] == first["quiet_run"] and r["validated_run"] == first["validated_run"]
        for r in rows), "missing gate confirmation")
    # Render keys include an epoch that changes with the build. Match the
    # scene, preset and decoded pictures, not a build-specific key or MP4.
    signatures = set()
    for row in rows:
        video = row["files"][0]
        signature = tuple(video[k] for k in ("package_hash", "preset_key", "decoded_sha256"))
        require(all(re.fullmatch(evidence.SHA, k) for k in signature) and video["codec"] == "hevc",
                "missing original identity")
        signatures.add(signature)
    require(len(signatures) == 1, "inconsistent original")
    data = pair["control_counters"]["direct_encode"]
    require(data["takes"] >= 4, "need at least four original files")
    return dict(data, observations_sha256=report["observations_sha256"],
                **{k: first[k] for k in ("quiet_run", "validated_run", "sitting", "binary")}), signatures.pop()


def compare(base, head):
    a, key_a = _series(*base)
    b, key_b = _series(*head)
    require(evidence.digest(base[0]) == evidence.digest(head[0]), "different plans")
    require(key_a == key_b, "input, preset or decoded output differs")
    before, after = base[1][0], head[1][0]
    identity = {k: before[k] for k in ("host", "boot", "device", "driver")}
    require(all(after[k] == v for k, v in identity.items()), "different machine or boot")
    require(all(a[k] != b[k] for k in ("commit", "sitting", "quiet_run", "validated_run")),
            "need two separately checked commits")
    left, right = a["elapsed_ns"], b["elapsed_ns"]
    lo, hi = min(right)-max(left), max(right)-min(left)
    signal = "slower: remeasure" if lo > 0 else "faster: remeasure" if hi < 0 else "overlap"
    return dict(provenance="unpaired direct-file screen only", signal=signal, change_range_ns=[lo, hi],
                case=before["case"], base=a, head=b, **identity)


def _size_point(records, height, *, seeded=False):
    plan, rows = records
    data, _ = _series(plan, rows, seeded=seeded)
    case, = plan["spec"]["cases"]
    first = rows[0]
    require(case["extent"] == [height*16//9, height] and case["sink"] == "hardware"
            and case["endpoint"] == "file", "expected a native file at the specified size")
    common = {k: v for k, v in case.items() if k not in ("name", "extent")}
    identity = {k: first[k] for k in ("host", "boot", "device", "driver", "binary")}
    videos = first["files"]
    identity.update(case=common, packages=[v["package_hash"] for v in videos],
                    epoch=videos[0]["render_epoch"])
    times = {}
    for row in rows:
        require(len(row["files"]) == 2, "expected original and edit")
        for i, video in enumerate(row["files"]):
            require(all(video[k] == case[k] for k in ("extent", "preset", "rate", "sink"))
                    and video["committed"] == case["frames"] and video["drained"] is True
                    and video["codec"] == "hevc" and video["render_epoch"] == identity["epoch"]
                    and video["package_hash"] == identity["packages"][i]
                    and video["preset_key"] == videos[0]["preset_key"]
                    and video["decoded_sha256"] == videos[i]["decoded_sha256"], "file mismatch")
        for phase, key in (("first", "first_ns"), ("edit", "wall_ns")):
            times.setdefault(row["arm"]+"."+phase, []).append(row[key])
    return dict(identity=identity, extent=case["extent"], times_ns=times,
                **{k: data[k] for k in ("validated_run", "quiet_run", "commit", "observations_sha256")})


def _matched(*points):
    require(all(p["identity"] == points[0]["identity"] for p in points), "different experiment or host")
    require(len({p[k] for p in points for k in ("quiet_run", "validated_run")}) == 2*len(points),
            "need separate validation and timing for each extent")


def size_forecast(low, mid):
    a, b = _size_point(low, 720), _size_point(mid, 1080)
    _matched(a, b)
    predictions, suspect = {}, []
    for key in a["times_ns"]:
        x, y = mean(a["times_ns"][key]), mean(b["times_ns"][key])
        # In 720p pixel units the areas are 1, 9/4 and 9. Extrapolate
        # without clipping: a bad fit is evidence against this proxy.
        slope = (y-x)*4/5
        if slope < 0 or x < slope:
            suspect.append(key)
        predictions[key] = dict(area=4*y, affine=x+8*slope)
    return dict(model="same-shot-size/1", target=[3840, 2160], inputs=[a, b],
                predicted_ns=predictions, negative_slope_or_intercept=sorted(suspect))


def _both(times):
    return {arm: times[arm+".first"] + times[arm+".edit"] for arm in ("redraw", "write-cache")}


def _one_edit(point):
    """Always make the original. With probability p, also do this specific edit once."""
    times = {key: mean(values) for key, values in point["times_ns"].items()}
    extra = times["write-cache.first"] - times["redraw.first"]
    saved = times["redraw.edit"] - times["write-cache.edit"]
    # Expected extra cost = extra - p * saved. No unique crossing for parallel lines.
    crossing = extra / saved if saved and 0 <= extra / saved <= 1 else None
    return dict(extent=point["extent"], total_ns=_both(times), extra_original_ns=extra,
                saved_edit_ns=saved, break_even_probability=crossing)


def size_score(low, mid, forecast, high):
    require(evidence.digest(size_forecast(low, mid)) == evidence.digest(forecast), "changed forecast or inputs")
    observed = _size_point(high, 2160)
    _matched(*forecast["inputs"], observed)
    error = {}
    for key, methods in forecast["predicted_ns"].items():
        actual = mean(observed["times_ns"][key])
        error[key] = {name: (prediction-actual)/actual for name, prediction in methods.items()}
    costs = [_one_edit(point) for point in (*forecast["inputs"], observed)]
    actual_totals = costs[-1]["total_ns"]
    decisions = {}
    for method in ("area", "affine"):
        times = {key: values[method] for key, values in forecast["predicted_ns"].items()}
        totals = _both(times)
        choice = regret = None
        # Rounding the two affine terms separately can break an exact tie.
        if min(times.values()) > 0 and not isclose(*totals.values(), rel_tol=1e-14):
            choice = min(totals, key=totals.get)
            regret = actual_totals[choice] - min(actual_totals.values())
        decisions[method] = dict(total_ns=totals, choice=choice, regret_ns=regret)
    return dict(provenance="same-shot resolution transfer; signed relative error, not independent projects",
                forecast_sha256=evidence.digest(forecast), observed=observed, error=error,
                one_edit=costs, predicted_policy=decisions)
