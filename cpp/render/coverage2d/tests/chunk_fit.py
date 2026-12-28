#!/usr/bin/env python3
"""THROWAWAY: prices of the 2D composite on the Mac from what pld-n5-chunk-times wrote. Nothing beside Python is needed.

  chunk_fit.py check LAPS FILE...                      1 unless every line is whole
  chunk_fit.py fit   PRICES.json REPORT.txt FILE...    the prices, in ns, and what they rest on
  chunk_fit.py judge PRICES.json REPORT.txt FILE...    adds: the chunks as the engine cuts them at those prices, against the bound

The prices are the cheapest that cover every chunk at twice its median lap, and those with a median over 1 ms at their slowest
lap too. No price is under its floor: what a term costs by itself, by a regression over all chunks (weighted by their times),
where that is more than three of its standard errors; else the scenes don't separate the term, and it keeps today's price.
"""
import json, statistics as st, sys

KEYS = "fixed units ids edged_tiles edged_entries edged_payload edged_depth complex_tiles complex_entries complex_masks complex_depth level_entries".split()
BOUND, CEILING, REAL = 8e6, 150e6, 75e6  # ns: the cut's bound; the ceiling on a price; and on the real time behind it
FULL = 1e6


def rows(paths): return [json.loads(l) for p in paths for l in open(p)]
def counts(h): return [1.0] + [float(h.get(k, 0)) for k in KEYS[1:]]
def price(p, h): return sum(p[k] * n for k, n in zip(KEYS, counts(h)))
def name(r): return f"{r['scene']} {r['h']} {r.get('what', r.get('kind'))}"


def check(laps, paths):
    for p in paths:
        r = rows([p])
        timed = [x for x in r if "ns" in x]
        bad = [x for x in timed if len(x["ns"]) != (50 if x["kind"] == "preflight" else laps) or min(x["ns"]) <= 0 or len(x["empty_ns"]) != len(x["ns"])]
        if not timed or bad or len({x["adapter"] for x in r}) != 1: sys.exit(f"{p}: {len(timed)} timed lines, {len(bad)} of them not whole")
        print(f"{p}: whole, {len(timed)} timed lines on {r[0]['adapter']}")


def cheapest(A, b, c, floor):
    """min c x, A x >= b, x >= floor: the simplex method on the dual, whose origin is a corner since c >= 0."""
    n, b = len(c), [bi - sum(a * f for a, f in zip(row, floor)) for row, bi in zip(A, b)]
    m = len(A)
    T = [[A[j][i] for j in range(m)] + [float(i == k) for k in range(n)] + [c[i]] for i in range(n)]
    z = [-v for v in b] + [0.0] * (n + 1)
    basis = [m + i for i in range(n)]
    for _ in range(20000):
        j = min(range(m + n), key=lambda q: z[q]) if _ < 5000 else next((q for q in range(m + n) if z[q] < -1e-9), 0)  # Bland's rule after a while
        if z[j] >= -1e-9: return [f + max(0.0, z[m + i]) for i, f in enumerate(floor)]
        ratio = [(T[i][-1] / T[i][j], basis[i], i) for i in range(n) if T[i][j] > 1e-12]
        if not ratio: raise SystemExit("the chunks can't be covered: a chunk that took time holds nothing")
        i = min(ratio)[2]
        q = T[i][j]
        T[i] = [v / q for v in T[i]]
        for k in range(n):
            if k != i and T[k][j]:
                q = T[k][j]
                T[k] = [v - q * w for v, w in zip(T[k], T[i])]
        q = z[j]
        z = [v - q * w for v, w in zip(z, T[i])]
        basis[i] = j
    raise SystemExit("the fit did not end")


def inverse(M):
    n = len(M)
    T = [list(r) + [float(i == j) for j in range(n)] for i, r in enumerate(M)]
    for i in range(n):
        k = max(range(i, n), key=lambda q: abs(T[q][i]))
        if abs(T[k][i]) < 1e-11: return None
        T[i], T[k] = T[k], T[i]
        q = T[i][i]
        T[i] = [v / q for v in T[i]]
        for k in range(n):
            if k != i and T[k][i]:
                q = T[k][i]
                T[k] = [v - q * w for v, w in zip(T[k], T[i])]
    return [r[n:] for r in T]


def alone(A, t):
    """What each term costs by itself: weighted least squares, the terms that come out negative left out one by one; with standard errors."""
    on = [k for k in range(len(KEYS)) if any(r[k] for r in A)]
    while on:
        X = [[r[k] / y for k in on] for r, y in zip(A, t)]
        s = [max(abs(r[i]) for r in X) for i in range(len(on))]
        X = [[v / w for v, w in zip(r, s)] for r in X]
        inv = inverse([[sum(r[i] * r[j] for r in X) for j in range(len(on))] for i in range(len(on))])
        if inv is None or len(X) <= len(on): return {}
        rhs = [sum(r[i] for r in X) for i in range(len(on))]
        p = [sum(a * b for a, b in zip(r, rhs)) for r in inv]
        left = sum((1 - sum(a * b for a, b in zip(r, p))) ** 2 for r in X) / (len(X) - len(on))
        worst = min(range(len(on)), key=lambda i: p[i])
        if p[worst] >= 0: return {KEYS[k]: (p[i] / s[i], (left * max(inv[i][i], 0)) ** .5 / s[i]) for i, k in enumerate(on)}
        del on[worst]
    return {}


def up(v):  # to three digits, never down
    from decimal import Decimal, ROUND_UP
    d = Decimal(v)
    return float(d.quantize(Decimal(1).scaleb(d.adjusted() - 2), rounding=ROUND_UP))


def tiles(x): return max(x["holds"].get("edged_tiles", 0), x["holds"].get("complex_tiles", 0))


def fit(out, report, paths):
    r = rows(paths)
    today = next(x["prices"] for x in r if x["kind"] == "prices")
    say = []
    ch = [x for x in r if x["kind"] == "chunk"]
    A, med, slow = [counts(x["holds"]) for x in ch], [st.median(x["ns"]) for x in ch], [max(x["ns"]) for x in ch]
    for x in r:
        if x["kind"] == "preflight": say.append(f"device steady ({x['scene']}, 50 laps of the records): {x['verdict']}; {x['within']} within 20 us of the least, {x['floor_ns'] / 1e3:.1f} us; empty bracket {st.median(x['empty_ns']) / 1e3:.1f} us")
    say += ["", "THE DEEP TILES, whole pass in one dispatch, ms: median, slowest; priced today; its tiles (of several, the time is only an upper bound for the deepest)"]
    near = [0, 0]
    for x in ch:
        if x["mode"] in ("first", "deep"):
            m, s = st.median(x["ns"]), max(x["ns"])
            if s > .5 * REAL: near[tiles(x) > 1] += 1
            say.append(f"  {x['scene']:28} {m / 1e6:8.2f} {s / 1e6:8.2f} {price(today, x['holds']) / 1e6:8.1f}   tiles {tiles(x)}, deepest {max(x['holds']['edged_depth'], x['holds']['complex_depth'])}, {m / max(x['holds']['edged_depth'], x['holds']['complex_depth'], 1) / 1e3:.2f} us an entry")
    say += [f"  {x['scene']:28} skipped: {x['why']}" for x in r if x["kind"] == "skipped"]
    if near[0]: say.append(f"  *** A DEEP TILE TOOK MORE THAN HALF OF {REAL / 1e6:.0f} ms: this goes to main before anything else ***")
    if near[1]: say.append(f"  {near[1]} passes of several tiles took more than half of {REAL / 1e6:.0f} ms: the engine stage times their dearest tiles by themselves")
    own = alone(A, med)
    floor, sure = [], {}
    for k in KEYS:
        v, e = own.get(k, (0, 0))
        sure[k] = v > 3 * e > 0
        floor.append(v if sure[k] else today[k])
    need = [max(2 * m, s if m > FULL else 0) for m, s in zip(med, slow)]
    def solve(need): return dict(zip(KEYS, map(up, cheapest([[v / n for v in a] for a, n in zip(A, need)], [1.0] * len(A), [sum(a[k] / n for a, n in zip(A, need)) for k in range(len(KEYS))], floor))))
    new, plain = solve(need), solve([2 * m for m in med])
    say += ["", "PRICES, ns: new; today; what the term costs by itself and its standard error"]
    for k in KEYS:
        v, e = own.get(k, (0, 0))
        say.append(f"  {k:16} {new[k]:12g} {today[k]:12g} {v:12.4g} {e:10.3g}   " + ("" if sure[k] else "NOT SEPARATED by these scenes: today's price is its floor"))
    say.append("  Covering the full chunks' slowest laps too " + ("changes nothing" if new == plain else f"raises them from {plain}"))
    assert min(new.values()) > 0
    low = [name(x) for x, m in zip(ch, med) if price(new, x["holds"]) < 2 * m * (1 - 1e-9)]
    say += ["", f"chunks with a median over half their price: {low or 'none'} of {len(ch)}"]
    say.append(f"at today's prices, medians over the price: {[name(x) for x, m in zip(ch, med) if price(today, x['holds']) < m] or 'none'}")
    say += ["", "SLOWEST LAP LESS THE MEDIAN, us, by the chunk's median: chunks, the middle one, the greatest; the middle one as a part of the median"]
    for lo, hi in ((0, 5e4), (5e4, 2e5), (2e5, 1e6), (1e6, 1e12)):
        d = sorted((s - m, (s - m) / m) for m, s in zip(med, slow) if lo <= m < hi)
        if d: say.append(f"  {lo / 1e3:6.0f} to {hi / 1e3:<8.0f} {len(d):4} {st.median(v[0] for v in d) / 1e3:8.1f} {d[-1][0] / 1e3:8.1f} {st.median(v[1] for v in d):7.0%}")
    say += ["", "WHOLE PASSES in one dispatch: median ms; priced today, times over; priced new, times over; the dearest term of the new price"]
    for x, m in zip(ch, med):
        if x["what"] != "all": continue
        a, b = price(today, x["holds"]), price(new, x["holds"])
        dear = max(KEYS, key=lambda k: new[k] * counts(x["holds"])[KEYS.index(k)])
        say.append(f"  {name(x):42} {m / 1e6:7.2f} | {a / 1e6:8.1f} {a / m:6.1f}x | {b / 1e6:8.1f} {b / m:6.1f}x  {dear}" + ("   over 4 times" if b > 4 * m else ""))
    say += ["", f"REFUSED at the new prices (a single tile over {CEILING / 1e6:.0f} ms; the engine stage says it for the scenes of several):"]
    say += [f"  {n}" for n in sorted({f"{name(x)}: {price(new, x['holds']) / 1e6:.0f} ms for {m / 1e6:.1f} real" for x, m in zip(ch, med) if x["mode"] in ("first", "deep") and tiles(x) == 1 and price(new, x["holds"]) > CEILING})] or ["  none of the deep tiles"]
    json.dump(new, open(out, "w"), indent=1)
    open(report, "w").write("\n".join(say) + "\n")
    print("\n".join(say))


def judge(prices, report, paths):
    r = rows(paths)
    p = json.load(open(prices))
    say = ["", "AS THE ENGINE CUTS AT THE NEW PRICES: the dearest chunks; price, median and slowest lap in ms; behind the filler, and a second after anything else"]
    worst = {}
    refused = sum(x["kind"] == "refused" for x in r)
    near = [name(x) for x in r if x["kind"] == "engine" and max(x["ns"]) > .5 * REAL]
    for x in r:
        if x["kind"] == "refused": say.append(f"  {x['scene']} {x['h']}: REFUSED: {x['text'][-300:]}")
        if x["kind"] != "engine": continue
        m, s = st.median(x["ns"]), max(x["ns"])
        w = worst.setdefault(x["how"], [0, 0, ""])
        w[0] = max(w[0], m)
        if s > w[1]: w[1], w[2] = s, name(x)
        note = "  MEDIAN OVER THE BOUND" if m >= BOUND else "  slowest lap over the bound" if s >= BOUND else ""
        if m > price(p, x["holds"]) / 2 * (1 + 1e-9): note += "  median over half its price"
        say.append(f"  {x['scene']:24} {x['h']:5} chunk {x['chunk']:3} of {x['chunks']:3} {x['how']:6} {x['price_ns'] / 1e6:7.2f} {m / 1e6:7.2f} {s / 1e6:7.2f}{note}")
    for how, (m, s, n) in worst.items():
        say.append(f"{how}: the greatest median {m / 1e6:.2f} ms, {m / BOUND:.2f} of the bound; the slowest lap {s / 1e6:.2f} ms, {s / BOUND:.2f} of the bound ({n})")
    ok = all(m < BOUND and s < CEILING for m, s, _ in worst.values())
    say.append(f"every median under {BOUND / 1e6:.0f} ms and every lap under {CEILING / 1e6:.0f}: {'yes' if ok and worst else 'NO'}; scenes refused: {refused}")
    if near: say.append(f"*** A CHUNK TOOK MORE THAN HALF OF {REAL / 1e6:.0f} ms: this goes to main before anything else: {near} ***")
    open(report, "a").write("\n".join(say) + "\n")
    print("\n".join(say))


if __name__ == "__main__":
    a = sys.argv
    if len(a) > 3 and a[1] == "check": check(int(a[2]), a[3:])
    elif len(a) > 4 and a[1] in ("fit", "judge"): {"fit": fit, "judge": judge}[a[1]](a[2], a[3], a[4:])
    else: sys.exit(__doc__)
