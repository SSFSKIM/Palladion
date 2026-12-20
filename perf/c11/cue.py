"""CPU-only identity of a native edit which moves an opening between locked cues."""
import json

from . import evidence, revision, suite


def movement(original, edit):
    changed = [i for i, (a, b) in enumerate(zip(original, edit, strict=True)) if a != b]
    novel = set(edit) - set(original)
    evidence.require(len(original) == 331 and changed == list(range(71, 146))
                     and original[70:125] == edit[92:147] and not novel,
                     "the edit must move the same 55 poses by 22 positions without adding keys")
    return dict(first=changed[0], last=changed[-1], changed=len(changed), moved=55, new_distinct=len(novel))


def record():
    from palladion.ir import container, schema_fb as fb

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
    return dict(shot, cpu=cpu, movement=movement(*streams))


if __name__ == "__main__":
    print(json.dumps(record(), indent=2))
