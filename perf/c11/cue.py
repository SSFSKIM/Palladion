"""CPU-only identity of a native edit which moves an opening between locked cues."""
import json
from pathlib import Path

if __package__:
    from . import evidence
else:
    import evidence


def movement(original, edit):
    changed = [i for i, (a, b) in enumerate(zip(original, edit, strict=True)) if a != b]
    novel = set(edit) - set(original)
    evidence.require(len(original) == 331 and changed == list(range(71, 146))
                     and original[70:125] == edit[92:147] and not novel,
                     "the edit must move the same 55 poses by 22 positions without adding keys")
    return dict(first=changed[0], last=changed[-1], changed=len(changed), moved=55, new_distinct=len(novel))


def check_pair(files, streams, input_sha256):
    """Device keys can differ from CPU keys; compare the move on the device itself."""
    expected = json.loads(Path(__file__).with_suffix(".json").read_bytes())
    evidence.require(input_sha256 == expected["edit_sha256"], "wrong cue input")
    for phase, video, keys in zip(("first", "edit"), files, streams, strict=True):
        cpu = expected["cpu"][phase]
        runs = 1 + sum(a != b for a, b in zip(keys, keys[1:]))
        evidence.require(video["package_hash"] == cpu["package_hash"]
                         and len(set(keys)) == cpu["distinct"] and runs == cpu["runs"],
                         f"wrong {phase} cue package or key inventory")
    evidence.require(movement(*streams) == expected["movement"], "wrong cue movement")


def record():
    from palladion.ir import container, schema_fb as fb
    from . import revision, suite

    shot = revision._shot("unroll")
    cpu, streams = {}, []
    with suite.private_build(shot) as (root, script, env):
        for phase, start in (("first", 70), ("edit", 92)):
            out = root/phase
            args = revision._phase_args(shot, script, phase)
            info, keys = suite._build(shot, script, out, env, args=args)
            pkg = fb.ScenePackage.GetRootAs(container.read((out/"scene.pldn").read_bytes()).ir, 0)
            timing, baked = pkg.Composition().Timing(), pkg.Baked()
            opening = [[baked.Solved(i).Start(), baked.Solved(i).End()] for i in range(baked.SolvedLength())
                       if timing.Intervals(i).Label() == b"open"]
            evidence.require(opening == [[start, start+54]] and info["distinct"] == info["runs"] == 104,
                             "unexpected solve or key inventory")
            cpu[phase] = dict(info, opening=opening[0])
            streams.append(keys)
    check_pair(list(cpu.values()), streams, shot["edit_sha256"])
    return dict(shot, cpu=cpu, movement=movement(*streams))


if __name__ == "__main__":
    print(json.dumps(record(), indent=2))
