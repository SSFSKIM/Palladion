"""Cost/quality study. Rows are against the continuous analytic exposure."""
import argparse
import json
from math import sqrt
from statistics import mean
from shot import Work, compile_stroke, expose, uniform

WIDTH, FRAMES = 32, 16


def render(fn, *args, **kwargs):
    return [fn(f, x, *args, **kwargs) for f in range(FRAMES) for x in range(WIDTH)]


def rms(err):
    return sqrt(mean(x*x for x in err))


def costs(image, setup):
    # Equal weights are a sensitivity anchor, not a time or instruction estimate.
    return {k: (sum(getattr(p.work, k) for p in image) + getattr(setup, k))/len(image)
            for k in vars(setup) if k != "peak"}


def report(name, image, ref, setup=None):
    err = [p.code-r.code for p, r in zip(image, ref)]
    f = [sum(p.energy for p in image[i:i+WIDTH]) for i in range(0, len(image), WIDTH)]
    g = [sum(p.energy for p in ref[i:i+WIDTH]) for i in range(0, len(ref), WIDTH)]
    de = [100*(a-b)/sum(g) for a, b in zip(f, g)]
    temporal = [y-x for x, y in zip(err, err[WIDTH:])]
    c = costs(image, setup or Work())
    peak = max(p.work.norms for p in image)
    print(f"{name:12} {sum(de):8.4f} {sum(map(abs,de)):8.4f} {rms(err):8.4f}"
          f" {max(map(abs,err)):8.4f} {rms(temporal):8.4f}",
          *(f"{c[k]:7.2f}" for k in ("norms", "lanes", "pieces", "runs", "sort")),
          f"{peak:5d} {sum(c.values()):9.2f}")
    worst = max(range(len(err)), key=lambda i: abs(err[i]))
    if name in ('8', 'unpaired', 'held flag'):
        print(f"  largest at f,x={divmod(worst, WIDTH)}: "
              f"{image[worst].code:.3f} vs {ref[worst].code:.3f}")


def experiment(phase=0., shift=0., rough=.04, pixels=False, dense=False):
    opts = dict(phase=phase, shift=shift, rough=rough)
    setup = Work()
    template = compile_stroke(setup)
    candidate = render(expose, **opts, pack=8, template=template)
    if pixels:
        print(json.dumps({"args": opts, "setup": vars(setup), "size": [WIDTH, FRAMES]}))
        for i, (code, energy, work) in enumerate(candidate):
            print(json.dumps([*divmod(i, WIDTH), code, energy, vars(work)]))
        return
    print(opts)
    print("schedule      E-bias% E-frame% code-RMS max-code  dT-RMS   norms   lanes  pieces"
          "    runs    sort  peak     units")
    analytic = render(expose, **opts, pack=1)
    assert all(a[:2] == b[:2] for a, b in zip(analytic, candidate))
    assert max(p.work.peak for p in candidate) <= 18
    report("interval", analytic, analytic)
    report("pack8", candidate, analytic, setup)
    steps = [4, 8, 10, 12, 16, 32, 64, 256]
    if dense:
        steps.extend([512, 1024])
    for n in steps:
        row = render(uniform, n, **opts)
        report(str(n), row, analytic)
        if n >= 256:
            assert all(a.work.runs == b.work.runs for a, b in zip(row, analytic))
    report("unpaired", render(uniform, 256, **opts, lose_pair=True), analytic)
    report("held flag", render(uniform, 256, **opts, hold_flag=True), analytic)
    print("pack8 units:", {k: round(v, 3) for k, v in costs(candidate, setup).items()})
    print("max norms/pack", max(p.work.peak for p in candidate),
          "max packs/pixel", max(p.work.packs for p in candidate),
          "template transitions", len(template[0]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--phase", type=float, default=0., help="shutter shift, multiples of 1/256")
    parser.add_argument("--shift", type=float, default=0., help="strip centre shift, px")
    parser.add_argument("--rough", type=float, default=.04, help="positive slope scale, px")
    parser.add_argument("--pixels", action="store_true", help="candidate only, JSON lines")
    parser.add_argument("--dense", action="store_true", help="also run 512 and 1024 midpoints")
    args = parser.parse_args()
    if not (-.5 <= args.phase <= .5 and (256*args.phase).is_integer()
            and -1 <= args.shift <= 1 and .001 <= args.rough <= .5):
        parser.error("phase in [-.5,.5] on 1/256 lattice, shift in [-1,1], rough in [.001,.5]")
    experiment(**vars(args))
