"""The looks `vivid` and `soft` from their page alone (docs/doperpowers/specs/2026-12-26-c4-vivid-soft.md), against its numbers.

    python vivid_soft.py [PAGE]      numpy and film_look.py beside it; exit 1 where a number differs
    python vivid_soft.py judge FILE  how far the engine's looks lie from the pages, on what pld_looks_gpu_test wrote (PALLADION_LOOKS_OUT)
"""
import math, pathlib, re, sys
import numpy as np
from film_look import A, I, O, film2

PEAKS = 1.0, 1000 / 203, 100.0


def vivid(L, P=1.0):
    c = np.maximum(np.linalg.inv(A) @ np.array(L, float), 0)
    n = c.min()
    c = c - (n - 6.25 * n * n if n < 0.08 else 0.04)
    top, d = c.max(), P - 0.76
    if top >= 0.76:
        to = P - d * d / (top + d - 0.76)
        g = 1 / (0.15 * (top - to) + 1)
        c = g * to / top * c + (1 - g) * to
    return np.clip(c, 0, P)


def low(x):
    t = min(max((math.log2(x) + 12.47393) / 16.499999, 0), 1)
    p = 0.002857 + t * (-0.1718 + t * (4.361 + t * (-28.72 + t * (92.06 + t * (-126.7 + t * (78.01 + t * -17.86))))))
    return max(p, 0) ** 2.2


Y0 = low(0.18)
S0 = (math.log(low(0.18 * math.exp(1e-5))) - math.log(low(0.18 * math.exp(-1e-5)))) / 2e-5


def curve(x, P):
    if P == 1 or x <= 0.18: return low(x)
    z = (x / 0.18) ** (S0 / (1 - Y0 / P))
    return P * z / (z + P / Y0 - 1)


def soft(L, P=1.0):
    x = np.maximum(np.array(I) @ np.maximum(L, 0), 1e-10)
    w = np.maximum(np.linalg.inv(O) @ np.array([curve(k, P) for k in x]) ** (1 / 2.2), 0)
    return np.clip(np.linalg.inv(A) @ w**2.2, 0, P)


def judge(path):
    v = np.fromfile(path, np.float32).astype(float)
    count, v = int(v[0]), v[1:].reshape(-1, 4)[:, :3]
    light, rest = v[:count], v[count:].reshape(-1, count, 3)
    code = lambda x: np.where(x <= 0.0031308, 12.92 * x, 1.055 * np.maximum(x, 1e-9) ** (1 / 2.4) - 0.055) * 255
    looks = {f"{name}, peak {P:.4g}": (f, P) for P in PEAKS for name, f in (("film", lambda L, P: film2(L, P, 4 < P < 5)), ("vivid", vivid), ("soft", soft))}
    for (name, (look, P)), got in zip(looks.items(), rest, strict=True):
        want = np.array([look(L, P) for L in light])
        off = np.abs(code(np.maximum(got, 0)) - code(np.maximum(want, 0))).max(1)
        at = off.argmax()
        print(f"{name}: over {count} colours at most {off.max():.3f} of 255 off, 99.9% under {np.quantile(off, 0.999):.4f}; at {light[at]}: {want[at]}, engine {got[at]}")


if __name__ == "__main__":
    if len(sys.argv) > 2: sys.exit(judge(sys.argv[2]))
    page = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path(__file__).parents[2] / "docs/doperpowers/specs/2026-12-26-c4-vivid-soft.md"
    numbers = lambda s: np.array([float(k) for k in s.split()])
    look, worst, count = None, 0.0, 0
    for line in page.read_text().splitlines():
        if m := re.match(r"\*Table (\w+)", line): look = {"vivid": vivid, "soft": soft}[m[1]]
        if not re.match(r"\|[^|]+\| -?[\d.]+ -?[\d.]+ -?[\d.]+ \|", line) or look is None: continue
        name, light, *outs = [k.strip() for k in line.strip("|").split("|")]
        for P, want in zip(PEAKS, outs, strict=True):
            got = look(numbers(light), P)
            off = np.abs(got - numbers(want)).max()
            worst, count = max(worst, off), count + 1
            if off > 6e-7: print(f"{name} at {P}: {got} and not {want}")
    print(f"{count} colours, the largest difference {worst:.1e}; y0 {Y0:.10f}, s0 {S0:.10f}")
    sys.exit(worst > 6e-7 or count != 144)
