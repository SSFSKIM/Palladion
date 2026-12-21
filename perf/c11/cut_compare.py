"""Compare a native cut to its historical timeline on the same build. No GPU or timing."""
import argparse
import json
import subprocess

from . import evidence, footprint, suite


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


def compare(native):
    legacy = suite.NATIVE_CUTS[native]
    shots = {}
    for name in (legacy, native):
        shots[name], = suite.catalog([name])["shots"]
    versions, keys = {}, {}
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
            versions[name]["revision"] = {k: impact(keys[name]["original"][k], keys[name]["edit"][k])
                                          for k in ("one", "eight")}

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
    return dict(versions=versions, migration=migration)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("native", choices=suite.NATIVE_CUTS)
    print(json.dumps(compare(parser.parse_args().native), indent=2))
