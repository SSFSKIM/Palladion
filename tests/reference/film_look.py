"""The look `film-2` from its page alone (docs/doperpowers/specs/2026-12-25-c4-film-look.md), against the page's numbers.

    python film_look.py [PAGE]        numpy alone; exit 1 where a number differs
"""
import math, pathlib, re, sys
import numpy as np

A = [[0.627403895934699, 0.3292830383778838, 0.043313065687417183], [0.069097289358232, 0.9195403950754588, 0.011362315566309173], [0.016391438875150224, 0.08801330787722578, 0.8955952532476239]]
B = [[0.822461968714362, 0.177538031285638, 0], [0.033194198850962, 0.966805801149038, 0], [0.01708263072112, 0.072397440663963, 0.910519928614917]]
I = [[0.856627153315983, 0.0951212405381588, 0.0482516061458583], [0.137318972929847, 0.761241990602591, 0.101439036467562], [0.11189821299995, 0.0767994186031903, 0.811302368396859]]
S = [[1.141732, -0.128736, -0.012996], [-0.038268, 1.051264, -0.012996], [-0.038268, -0.128736, 1.167004]]
O = [[0.899796955911611, 0.0871996192028351, 0.013003424885555], [0.11142098895748, 0.875575586156966, 0.0130034248855548], [0.11142098895748, 0.0871996192028349, 0.801379391839686]]


def today(x):
    t = min(max((math.log2(x) + 12.969008) / 16.499999, 0), 1)
    p = 0.002857 + t * (-0.1718 + t * (4.361 + t * (-28.72 + t * (92.06 + t * (-126.7 + t * (78.01 + t * -17.86))))))
    return max(p, 0) ** 2.64


Y0 = today(0.18)
S0 = (math.log(today(0.18 * math.exp(1e-5))) - math.log(today(0.18 * math.exp(-1e-5)))) / 2e-5


def long(x, P):
    n = S0 / (1 - Y0 / P)
    z = x**n
    return P * z / (z + 0.18**n * (P / Y0 - 1))


def C(x, P): return today(x) if P == 1 or x <= 0.18 else long(x, P)


def ease(x):
    u = min(max(x, 0), 1)
    return u * u * (3 - 2 * u)


def F(L, P):
    x = np.maximum(np.array(I) @ np.maximum(L, 0), 1e-10)
    v = np.array([C(k, P) for k in x]) ** (1 / 2.2)
    w = np.maximum(np.linalg.inv(O) @ (np.array(S) @ v), 0)
    return np.clip(np.linalg.inv(A) @ w**2.2, 0, P)


def film2(L, P=1.0, p3=False):
    L = np.array(L, float)
    l, f = np.linalg.inv(A) @ L, F(L, P)
    c = np.maximum(l, 0)
    m = max(c.max(), 1e-10)
    q = c / m
    t, e = max(C(m, P), f.max()), 0.06 * max(m - 1, 0)
    G = t * (q + (1 - q) * e / (1 + e))
    a = 0.75 - 0.25 * ease(m - 1)
    h = a * ease((t - 0.12) / 0.43)
    r, g, b = np.sqrt(q)
    hue = 2 - (r - b) / (g - b) if g > r and r > b else (g - b) / max(r - b, 1e-9)
    skin = ease((hue - 0.06) / 0.30) * ease((1.3 - hue) / 0.8) * ease(b / 0.2)
    out = f + h * (1 - skin) * (G - f)
    if p3:
        d, y = np.linalg.inv(B) @ np.maximum(np.array(B) @ l, 0) / m, max(-l.min(), 0) / m
        out = out + a * y / (y + 0.05) * t * (d - q) / (1 + e)
    return out


if __name__ == "__main__":
    page = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path(__file__).parents[2] / "docs/doperpowers/specs/2026-12-25-c4-film-look.md"
    rows = [[k.strip() for k in line.strip("|").split("|")] for line in page.read_text().splitlines() if re.match(r"\|[^|]+\| [-\d]", line)]
    worst, numbers = 0.0, lambda s: np.array([float(k) for k in s.split()])
    for name, _, light, *out in rows:
        for got, want in zip((film2(numbers(light)), film2(numbers(light), 1000 / 203, True)), out):
            off = np.abs(got - numbers(want)).max()
            worst = max(worst, off)
            if off > 6e-7: print(f"{name}: {got} and not {want}")
    assert len(rows) == 28, len(rows)
    assert abs(Y0 - 0.2148482042) < 1e-10 and abs(S0 - 0.8424002094) < 1e-8, (Y0, S0)
    x = np.exp2(np.linspace(math.log2(0.18), 16, 4000))
    print("long at P = 1 lies within %.1f%% of today's" % (100 * max(abs(long(k, 1) / today(k) - 1) for k in x)))
    print(f"{2 * len(rows)} colours, the largest difference {worst:.1e}")
    sys.exit(worst > 6e-7)
