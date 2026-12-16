"""Cost/quality study. Rows are against the continuous analytic exposure."""
from math import sqrt
from statistics import mean
from shot import expose, uniform

WIDTH, FRAMES = 32, 16


def render(fn, *args, **kwargs):
    return [fn(f, x, *args, **kwargs) for f in range(FRAMES) for x in range(WIDTH)]


def rms(err):
    return sqrt(mean(x*x for x in err))


def report(name, image, ref):
    err = [p.code-r.code for p, r in zip(image, ref)]
    f = [sum(p.energy for p in image[i:i+WIDTH]) for i in range(0, len(image), WIDTH)]
    g = [sum(p.energy for p in ref[i:i+WIDTH]) for i in range(0, len(ref), WIDTH)]
    de = [100*(a-b)/sum(g) for a, b in zip(f, g)]
    temporal = [y-x for x, y in zip(err, err[WIDTH:])]
    work = [mean(getattr(p.work, k) for p in image)
            for k in ('norms', 'lanes', 'labels', 'runs', 'cuts')]
    peak = max(p.work.norms for p in image)
    print(f"{name:12} {sum(de):8.4f} {sum(map(abs,de)):8.4f} {rms(err):8.4f}"
          f" {max(map(abs,err)):8.4f} {rms(temporal):8.4f}",
          *(f"{w:7.2f}" for w in work), f"{peak:5d}")
    worst = max(range(len(err)), key=lambda i: abs(err[i]))
    if name in ('8', 'unpaired', 'held flag'):
        print(f"  largest at f,x={divmod(worst, WIDTH)}: "
              f"{image[worst].code:.3f} vs {ref[worst].code:.3f}")


if __name__ == "__main__":
    print("schedule      E-bias% E-frame% code-RMS max-code  dT-RMS   norms   lanes  labels"
          "    runs    cuts  peak")
    analytic = render(expose)
    report("interval", analytic, analytic)
    for n in (4, 8, 16, 32, 64, 256, 512, 1024):
        row = render(uniform, n)
        report(str(n), row, analytic)
        if n >= 256:
            assert all(a.work.runs == b.work.runs for a, b in zip(row, analytic))
    report("unpaired", render(uniform, 256, lose_pair=True), analytic)
    report("held flag", render(uniform, 256, hold_flag=True), analytic)
