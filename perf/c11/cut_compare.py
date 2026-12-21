"""Compare a native cut to its historical timeline on the same build. No GPU or timing."""
import argparse
import json
import subprocess

from . import evidence, footprint, native_panel, suite


def impact(a, b):
    ranges = []
    for i, (x, y) in enumerate(zip(a, b, strict=True)):
        if x != y:
            if ranges and ranges[-1][1] == i:
                ranges[-1][1] += 1
            else:
                ranges.append([i, i+1])
    return dict(changed=sum(end-start for start, end in ranges), changed_ranges=ranges,
                shared_distinct=len(set(a) & set(b)), new_distinct=len(set(b) - set(a)))


def reuse(keys, pictures, revised_keys, revised_pictures):
    """Charge every position against all of the first film, before deduplication."""
    evidence.require(len(keys) == len(revised_keys), "different cut lengths")
    delta = native_panel.contrast(dict(keys=keys, pictures=pictures),
                                  dict(keys=revised_keys, pictures=revised_pictures))
    counts = {kind: {k: delta[kind][k] for k in ("changed", "novel_positions", "novel_distinct")}
              for kind in ("keys", "pictures")}
    return dict(**counts, novel_key_old_picture=sum(b-a for a, b in delta["novel_key_old_overlay"]))


def compare(native, *, all_pictures=False):
    legacy = suite.NATIVE_CUTS[native]
    shots = {}
    for name in (legacy, native):
        shots[name], = suite.catalog([name])["shots"]
    versions, keys, overlays = {}, {}, {}
    with suite.private_build(shots[legacy]) as (root, script, env):
        for name, shot in shots.items():
            if name == native:
                script = suite.stage(shot, root)
            versions[name] = dict(edit_sha256=shot["edit_sha256"])
            keys[name] = {}
            for phase in ("original", "edit"):
                if phase == "edit":
                    suite.edit(shot, script)
                out = root/(name+"-"+phase)
                info, one = suite._build(shot, script, out, env)
                raw = subprocess.check_output([suite.IR, "keys", out/"scene.pldn", "--steps", "8"], env=env)
                rows = list(map(json.loads, raw.splitlines()))
                evidence.require([r["frame"] for r in rows] == list(range(len(one))), "wrong shutter timeline")
                eight = [r["frame_key"] for r in rows]
                keys[name][phase] = dict(one=one, eight=eight)
                versions[name][phase] = dict(info, eight_step_digest=evidence.digest(eight))
                if all_pictures:
                    images = native_panel.pictures(out/"scene.pldn", env, one)
                    overlays[name, phase] = (one, images)
                    versions[name][phase]["overlay_digest"] = evidence.digest(images)
            versions[name]["revision"] = {k: impact(keys[name]["original"][k], keys[name]["edit"][k])
                                          for k in ("one", "eight")}
            if all_pictures:
                versions[name]["revision"]["reuse_1080p_one_step"] = reuse(
                    *overlays[name, "original"], *overlays[name, "edit"])

        migration = {}
        for phase in ("original", "edit"):
            old = root/(legacy+"-"+phase)/"scene.pldn"
            new = root/(native+"-"+phase)/"scene.pldn"
            raw = subprocess.check_output([suite.BIN/"pld-picture-pairs", old, "edits", new], env=env)
            a, b = keys[legacy][phase], keys[native][phase]
            delta = footprint.reduce(a["one"], b["one"], map(json.loads, raw.splitlines()))
            migration[phase] = dict(one=impact(a["one"], b["one"]), eight=impact(a["eight"], b["eight"]),
                                    overlay_1080p_one_step=delta["changed"],
                                    peak_pixels=max((v for _, v, _ in delta["counts"]), default=0))
            if all_pictures:
                stats = reuse(*overlays[legacy, phase], *overlays[native, phase])
                evidence.require(stats["pictures"]["changed"] == delta["changed"]["positions"] - delta["changed"]["equal"],
                                 "overlay probes disagree")
                migration[phase]["reuse_1080p_one_step"] = stats
    return dict(versions=versions, migration=migration)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("native", choices=suite.NATIVE_CUTS)
    parser.add_argument("--reuse", action="store_true", help="rasterize every position to also measure content reuse")
    args = parser.parse_args()
    print(json.dumps(compare(args.native, all_pictures=args.reuse), indent=2))
