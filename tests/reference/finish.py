"""The finish of a picture from its page alone (docs/doperpowers/specs/2026-12-26-c4-finish.md): numpy and film_look.py beside it.

    python finish.py [PAGE]          the page's tables of numbers; exit 1 where one differs
    python finish.py ask DIR         writes lights into DIR, and DIR/run.sh, by which pld-finish-run RUN=... finishes them on a GPU
    python finish.py judge DIR       how far the engine's pictures lie from the page
"""
import math, pathlib, re, sys
import numpy as np
from film_look import film2
from film_look import Y0 as FILM_GREY, S0 as FILM_SLOPE
from vivid_soft import Y0 as SOFT_GREY, S0 as SOFT_SLOPE

PQ = 1000 / 203
ONTO = {  # linear light over sRGB's primaries to the output's, by rows
    "sRGB": np.eye(3), "Rec.709": np.eye(3),
    "Display P3": np.array([[0.822461968714362, 0.177538031285638, 0], [0.033194198850962, 0.966805801149038, 0], [0.01708263072112, 0.072397440663963, 0.910519928614917]]),
    "PQ": np.array([[0.627403895934699, 0.3292830383778838, 0.043313065687417183], [0.069097289358232, 0.9195403950754588, 0.011362315566309173], [0.016391438875150224, 0.08801330787722578, 0.8955952532476239]])}
PEAK = {"sRGB": 1.0, "Rec.709": 1.0, "Display P3": 1.0, "PQ": PQ}
LUMA = np.array([0.2126, 0.7152, 0.0722])
BLOOM, HALATION = ((5 / 1080, 0.40), (22 / 1080, 0.33), (95 / 1080, 0.27)), ((7 / 1080, 0.7), (20 / 1080, 0.3))
RED = np.array([1, 0.22, 0.04])


def encode(x):
    a = np.abs(x)
    return np.sign(x) * np.where(a <= 0.0031308, 12.92 * a, 1.055 * np.maximum(a, 1e-30) ** (1 / 2.4) - 0.055)


def decode(e):
    a = np.abs(e)
    return np.sign(e) * np.where(a <= 0.04045, a / 12.92, ((a + 0.055) / 1.055) ** 2.4)


# ---- The spread. Lights are boxes (left, top, right, bottom, colour) in heights of the picture, over an even colour.

def glows(v, level):
    """Bloom's three numbers and halation's one."""
    m = max(v)
    return np.append(np.array(v) * max(m - level, 0) / max(m, 1e-30), max(m - max(level, 1), 0))


erf = np.vectorize(math.erf)


def within(x, a, b, s):
    return (erf((b - x) / (s * math.sqrt(2))) - erf((a - x) / (s * math.sqrt(2)))) / 2


def spread(x, y, wide, even, boxes, level, bloom, halation):
    """What is added at x (across) and y (down), from the picture's corner."""
    def mean(s):
        inside = np.outer(within(y, 0, 1, s), within(x, 0, wide, s))
        out = inside[..., None] * glows(even, level)
        for a, t, b, u, colour in boxes:
            out = out + np.outer(within(y, t, u, s), within(x, a, b, s))[..., None] * (glows(colour, level) - glows(even, level))
        return inside[..., None], out

    def mixed(widths):
        each = [mean(s) for s, _ in widths]
        far = each[-1][1] / each[-1][0]
        near = far
        for i, got in each[:-1]:
            t = np.clip(got / i / np.where(far == 0, 1, far), 0, 1)
            near = near * t * (2 - t)
        return sum(share * (got + (1 - i) * near) for (_, share), (i, got) in zip(widths, each))

    return bloom * mixed(BLOOM)[..., :3] + halation * mixed(HALATION)[..., 3:] * RED


def veil(x, y, wide, pixel, boxes, glare, half):
    """Of boxes of light alone, each cut into pixels. `half`: half of the picture's height one unit ahead of the eye."""
    def ways(x, y):
        v = np.stack([(x - wide / 2) * 2 * half, (y - 0.5) * 2 * half, np.ones_like(x)], -1)
        n = np.linalg.norm(v, axis=-1, keepdims=True)
        return v / n, n[..., 0]

    at, _ = ways(*np.meshgrid(x, y))
    out = np.zeros(at.shape)
    for a, t, b, u, colour in boxes:
        for q in np.arange(t + pixel / 2, u, pixel):
            for p in np.arange(a + pixel / 2, b, pixel):
                to, n = ways(np.array(p), np.array(q))
                angle = np.degrees(2 * np.arcsin(np.linalg.norm(at - to, axis=-1) / 2))
                out += (10 * (pixel * 2 * half) ** 2 / n**3 / (angle**2 + 0.0625))[..., None] * np.maximum(colour, 0) * (1 - 1 / max(max(colour), 1))
    return glare * out


# ---- What the spread does to a place, in a frame with 3D

LEAST = {"film": FILM_GREY, "soft": SOFT_GREY, "vivid": 0.76}  # what a grey is shown as up to which every screen shows the same
MOST = {"film": 3.530991, "soft": 4.026069}                      # in stops, the light past which an ordinary screen shows no more


def grey(look, stops, P):
    """What the look shows of a grey of 2^stops, on a screen whose brightest is P."""
    x = np.exp2(stops)
    if look == "vivid":
        c, d = x - np.where(x < 0.08, x - 6.25 * x * x, 0.04), P - 0.76
        return np.where(c < 0.76, c, P - d * d / (np.maximum(c, 0.76) + d - 0.76))
    low, power, y0, s0 = (-12.969008, 2.64, FILM_GREY, FILM_SLOPE) if look == "film" else (-12.47393, 2.2, SOFT_GREY, SOFT_SLOPE)
    t = np.clip((stops - low) / 16.499999, 0, 1)
    y = np.maximum(np.polyval([-17.86, 78.01, -126.7, 92.06, -28.72, 4.361, -0.1718, 0.002857], t), 0) ** power
    if P == 1: return y
    z = np.exp2((stops - math.log2(0.18)) * s0 / (1 - y0 / P))
    return np.where(x > 0.18, P * z / (z + P / y0 - 1), y)


def across(look, v, P, Q):
    """What a grey that a screen of P shows as v is on one of Q."""
    v = np.asarray(v, float)
    low, high = np.full(v.shape, -3.0), np.full(v.shape, MOST.get(look, 60.0) if P == 1 else 60.0)
    end = high.copy()
    for _ in range(70):
        mid = (low + high) / 2
        less = grey(look, mid, P) < v
        low, high = np.where(less, mid, low), np.where(less, high, mid)
    return np.where(v <= LEAST[look], v, grey(look, np.minimum(high, end), Q))


def up(look, s, P): return np.maximum(across(look, s, P, 100.0), s)
def down(look, h, P): return np.where(np.asarray(h) >= 100, grey(look, MOST.get(look, 60.0) if P == 1 else 60.0, P), across(look, np.minimum(h, 99.999999), 100.0, P))


def spread_over(x, y, T, level, bloom, halation=0, look="film", P=1.0):
    """What a place comes to that shows x here and y on a screen of 100, with T of the spread there."""
    x, y, T = np.broadcast_arrays(x, y, T)
    s, bright, t = (v.max(-1, keepdims=True) for v in (x, y, T))
    over = np.maximum(bright - level, 0)
    own = bloom * y * over ** 2 / (over + 4) / np.maximum(bright, 1e-30) + halation * np.maximum(bright - max(level, 1), 0) * RED
    L, h = own.max(-1, keepdims=True), np.maximum(up(look, s, P), bright)
    lit = s > 0
    of = x / np.where(lit, s, 1)
    H = np.where(lit, of * h, x) + np.where(L < t, T * (1 - L / np.where(t > 0, t, 1)), np.where(lit, (t - L) * of, 0))
    m = H.max(-1, keepdims=True)
    return np.where(m > 0, H * np.maximum(s + down(look, m, P) - down(look, h, P), 0) / np.where(m > 0, m, 1), H)


# ---- What is done to a pixel by itself

def corners(u, v, k):
    """u, v: -1 to 1 across and down."""
    t = np.clip((u * u + v * v - 0.35) / 1.55, 0, 1)
    return np.maximum(1 - k * t * t * (3 - 2 * t), 0)


def graded(x, contrast=1, around=0.18, saturation=1, kept=1, darks=(0, 0, 0), lights=(0, 0, 0), P=1.0):
    if contrast > 1:
        top = encode(np.array(P))
        q = np.clip(encode(np.array(around)) / top, 1e-4, 0.999)
        t = encode(x) / top
        inner = (t > 0) & (t < 1)
        s = np.where(inner, t, 0.5)
        odds = (s / (1 - s)) ** contrast * (q / (1 - q)) ** (1 - contrast)
        each = np.where(inner, decode(top * odds / (1 + odds)), x)
        was, now = (np.maximum(x, 0) @ LUMA)[..., None], (np.maximum(each, 0) @ LUMA)[..., None]
        held = each.max(-1, keepdims=True)
        now = np.minimum(now, np.maximum(held, 0))  # a grey's sum could round to above its channels
        own = np.where(was > 1e-6, x * now / np.where(was > 1e-6, was, 1), each)
        most = own.max(-1, keepdims=True)
        own = np.where(most > held, now + (own - now) * (held - now) / np.where(most > held, most - now, 1), own)
        x = own + kept * (each - own)
    elif contrast < 1:
        x = x * (np.maximum(x @ LUMA, 1e-6) / around)[..., None] ** (contrast - 1)
    y = (x @ LUMA)[..., None]
    strong = np.clip((x.max(-1, keepdims=True) - x.min(-1, keepdims=True)) / np.maximum(x.max(-1, keepdims=True), 1e-6), 0, 1)
    x = y + (1 + (saturation - 1) * (1 - (1 - kept) * strong) if saturation > 1 else saturation) * (x - y)
    if any(darks) or any(lights):
        e = encode(x)
        k = np.clip(e @ LUMA, 0, 1)[..., None]
        x = decode(e + (1 - k) ** 3 * np.array(darks) + k * k * np.array(lights))
    return x


def late(v, r):
    return v / (1 + (v / r) ** 4) ** 0.25 if r > 0 else 0 * v


def bent(x, output="sRGB"):
    M, r = ONTO[output], PEAK[output] - 1
    u = x @ M.T
    m = u.max(-1, keepdims=True)
    o = np.maximum(m - 1, 0)
    c = np.maximum(u, 0)
    a = c + 0.035 * o * np.exp(-o / 40)
    each = np.where(a > 1, 1 + late(np.maximum(a - 1, 0), r), a)
    top = 1 + late(o, r)
    held = top * (1 - (1 - c / np.maximum(m, 1)) * np.exp(-0.35 * (np.maximum(m, 1) / top - 1)))
    s = 0.5 * np.exp(-o / 3)
    return np.where(m > 1, ((1 - s) * each + s * held) @ np.linalg.inv(M).T, x)


# ---- The page's own numbers

FILM = dict(contrast=1.175, around=0.214, saturation=1.075)


def tables(page):
    rows, inside = {}, None
    for line in page.read_text().splitlines():
        if m := re.match(r"\*Table (\w+)", line): inside = m[1]
        elif line.startswith("|") and inside and re.match(r"\| *-?[\d.]", line): rows.setdefault(inside, []).append([k.strip() for k in line.strip("|").split("|")])
    return rows


def own(page):
    numbers = lambda s: np.array([float(k) for k in s.split()])
    got, worst = tables(page), 0
    def check(what, value, want):
        nonlocal worst
        off = np.abs(np.asarray(value) - numbers(want)).max()
        worst = max(worst, off if off == off else math.inf)
        if not off <= 6e-7: print(f"{what}: {value} and not {want}")
    square = lambda side, colour: [(0.8 - side / 2, 0.5 - side / 2, 0.8 + side / 2, 0.5 + side / 2, colour)]
    for r, near in got["glow"]:
        check("glow " + r, spread(np.array([0.8 + float(r)]), np.array([0.5]), 1.6, (0, 0, 0), square(0.01, (12, 8, 3)), 1, 0.28, 0.15)[0, 0], near)
    for a, near in got["veil"]:
        check("veil " + a, veil(np.array([0.8 + math.tan(math.radians(float(a))) / 0.4]), np.array([0.5]), 1.6, 0.0005, square(0.01, (400, 300, 100)), 1, 0.2)[0, 0], near)
    for name, film, much in [(k[0], k[1], k[2]) for k in got["corners"]]:
        check("corners " + name, corners(*numbers(name), float(film)), much)
    for x, sdr, pq, less, tint in got["grade"]:
        v = numbers(x)
        check("grade " + x, graded(v, **FILM), sdr), check("grade on PQ " + x, graded(v, **FILM, P=PQ), pq), check("less " + x, graded(v, 0.8, 0.18), less)
        check("tint " + x, graded(v, darks=(-0.02, 0, 0.03), lights=(0.04, 0.01, -0.05)), tint)
    for x, none, third, pq in got["kept"]:
        v = numbers(x)
        check("kept 0 " + x, graded(v, **FILM, kept=0), none), check("kept .35 " + x, graded(v, **FILM, kept=0.35), third), check("kept 0 on PQ " + x, graded(v, **FILM, kept=0, P=PQ), pq)
    for x, *outs in got["bend"]:
        for output, want in zip(("sRGB", "Display P3", "PQ"), outs): check(f"bend {output} {x}", bent(numbers(x), output), want)
    greys = np.repeat(np.linspace(0, 1, 4097)[:, None], 3, axis=1)  # each stays that grey, though its brightness is a sum that rounds
    for kept in (0, 0.35): check(f"greys at {kept}", (graded(greys, **FILM, kept=kept) - graded(greys, **FILM)).ravel(), "0")
    for l, spread_, sdr, pq in got["place"]:
        v, T = numbers(l), numbers(spread_)
        for P, want in ((1.0, sdr), (PQ, pq)):
            shown, out = want.split(",")
            check(f"place at {P}, shown, {l}", film2(v, P, P > 1), shown), check(f"place at {P}, {l}", spread_over(film2(v, P, P > 1), film2(v, 100.0), T, 0.6, 0.14, 0, "film", P), out)
    print(f"{sum(map(len, got.values()))} rows in {len(got)} tables, the largest difference {worst:.1e}")
    return worst > 6e-7 or set(got) != {"glow", "veil", "corners", "grade", "kept", "bend", "place"}


# ---- Against the engine

def ramp():
    """Every row a colour, from 0 to 8 along it, half of the way below white."""
    along = np.concatenate([np.linspace(0, 1, 256, endpoint=False), np.exp2(np.linspace(0, 3, 256))])
    colours = [(1, 1, 1), (1, 0.05, 0.02), (1, 0.5, 0.1), (0.1, 1, 0.2), (0.05, 0.2, 1), (1, -0.1, 0.1), (0.9, 0.8, 1), (0.2, 0.9, 1)]
    return np.repeat(np.array([[a * np.array(c) for a in along] for c in colours]), 8, axis=0)


def boxed(w, h, even, boxes):
    v = np.tile(np.array(even, float), (h, w, 1))
    for a, t, b, u, colour in boxes: v[t:u, a:b] = colour
    return v


LAMPS = [(400, 500, 412, 512, (20, 12, 6)), (0, 800, 8, 808, (8, 9, 12)), (700, 200, 760, 260, (1, 0.9, 0.7))]  # px at 1080 lines
FAINT, DARK = (0.02, 0.03, 0.05), (0, 0, 0)
GRADE = dict(contrast=1.175, pivot=0.214, saturation=1.075)
CASES = {  # width, height, light, what is asked, output
    **{f"glow{h}": (h * 8 // 9, h, (FAINT, LAMPS), {"bloom": 0.28, "from": 1, "halation": 0.15}, "sRGB") for h in (540, 1080, 2160)},
    "glow06": (960, 1080, (FAINT, LAMPS), {"bloom": 0.28, "from": 0.6}, "sRGB"),
    "glowall": (960, 1080, (FAINT, LAMPS), {"bloom": 0.07, "from": 0}, "sRGB"),
    "glare": (960, 1080, (DARK, [(480, 540, 490, 550, (420, 400, 470))]), {"glare": 1}, "sRGB"),
    "corners": (960, 540, (( 0.5, 0.3, 0.2), []), {"vignette": 0.4}, "sRGB"),
    **{f"grade {o}": (512, 64, None, GRADE, o) for o in PEAK},
    "kept": (512, 64, None, dict(GRADE, contrast_color=0.0), "sRGB"),
    "less": (512, 64, None, dict(contrast=0.8, saturation=0.9), "sRGB"),
    "tints": (512, 64, None, dict(shadows=(-0.02, 0, 0.03), lights=(0.04, 0.01, -0.05)), "sRGB"),
    "exposure": (512, 64, None, dict(exposure=0.25), "PQ"),
    "film sRGB": (960, 1080, (FAINT, LAMPS), {"bloom": 0.14, "from": 0.6, "vignette": 0.4, **GRADE, "contrast_color": 0.35}, "sRGB"),
    "film PQ": (960, 1080, (FAINT, LAMPS), {"bloom": 0.14, "from": 0.6, "vignette": 0.4, **GRADE, "contrast_color": 0.35}, "PQ"),
    **{f"grain{h}": (h, h, ((float(decode(np.array(0.5))),) * 3, []), {"grain": 0.0075}, "sRGB") for h in (540, 1080, 2160)},
}


def light_of(case):
    w, h, what, *_ = CASES[case]
    if what is None: return ramp()
    even, boxes = what
    return boxed(w, h, even, [(*(int(k * h // 1080) for k in b[:4]), b[4]) for b in boxes]).astype(np.float16).astype(float)


def ask(folder):
    folder.mkdir(parents=True, exist_ok=True)
    lines = ["set -e; cd \"$(dirname \"$0\")\""]
    for case, (w, h, _, words, output) in CASES.items():
        name = case.replace(" ", "_")
        np.concatenate([light_of(case), np.ones((h, w, 1))], -1).astype(np.float16).tofile(folder / f"{name}.half")
        said = {"bloom": 0, "halation": 0, "grain": 0, **words}
        lines.append(" ".join(["\"$RUN\"", f"{name}.half", str(w), str(h), f"light={name}.float", f"'output={output}'", "bits=24", *(f"{k}={','.join(map(str, v)) if isinstance(v, tuple) else v}" for k, v in said.items())]))
    (folder / "run.sh").write_text("\n".join(lines) + "\n")


def told(case):
    """The page's picture."""
    w, h, what, words, output = CASES[case]
    x = light_of(case) * words.get("exposure", 1)
    if what and ("bloom" in words or "glare" in words):
        across, down = (np.arange(w) + 0.5) / h, (np.arange(h) + 0.5) / h
        boxes = [(*(int(k * h // 1080) / h for k in b[:4]), b[4]) for b in what[1]]
        if "bloom" in words:
            level, m = words["from"], x.max(-1, keepdims=True)
            x = x - words["bloom"] * x * np.maximum(m - level, 0) / np.maximum(m, 1e-30) + spread(across, down, w / h, what[0], boxes, level, words["bloom"], words.get("halation", 0))
        else: x = x + veil(across, down, w / h, 1 / h, boxes, words["glare"], 0.2)
    if "vignette" in words: x = x * corners(*np.meshgrid((np.arange(w) + 0.5) * 2 / w - 1, (np.arange(h) + 0.5) * 2 / h - 1), words["vignette"])[..., None]
    x = graded(x, words.get("contrast", 1), words.get("pivot", 0.18), words.get("saturation", 1), words.get("contrast_color", 1), words.get("shadows", DARK), words.get("lights", DARK), PEAK[output])
    return bent(x, output)


def judge(folder):
    print("codes of 255, of the picture's light in sRGB's code, which goes on above white")
    for case, (w, h, _, words, output) in CASES.items():
        got = np.fromfile(folder / f"{case.replace(' ', '_')}.float", np.float32).reshape(h, w, 4)[..., :3].astype(float)
        if "grain" in words:
            g = (encode(got) - 0.5) / (0.8 * words["grain"])
            by = lambda d: float((g[:, d:, 1] * g[:, :-d, 1]).mean() / g[..., 1].var())
            print(f"{case}: mean {g.mean():+.4f}, deviation {g.std():.4f}, between colours {np.corrcoef(g[..., 0].ravel(), g[..., 1].ravel())[0, 1]:.4f}, "
                  f"1, 2 and 3 px apart {by(1):.3f} {by(2):.3f} {by(3):.3f}; the mean light is off by {got.mean() / decode(np.array(0.5)) - 1:+.1e}")
            continue
        want = told(case)
        off = np.abs(encode(got) - encode(want)) * 255
        at = np.unravel_index(off.argmax(), off.shape)
        print(f"{case}: at most {off.max():.3f}, at {at[1]}, {at[0]} ({want[at[:2]].round(4)}, engine {got[at[:2]].round(4)}); mean {off.mean():.4f}; 99.9% under {np.quantile(off, 0.999):.3f}")


if __name__ == "__main__":
    if len(sys.argv) > 2: sys.exit({"ask": ask, "judge": judge}[sys.argv[1]](pathlib.Path(sys.argv[2])))
    sys.exit(own(pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path(__file__).parents[2] / "docs/doperpowers/specs/2026-12-26-c4-finish.md"))
