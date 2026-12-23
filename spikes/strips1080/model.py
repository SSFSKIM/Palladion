"""What strips would cost the L4's two encoder engines at 1080p, beside two sessions of whole pictures, from collect.py's
files. A picture costs an engine 0.0765 ms and 1 ms for every 2.09 million pixels (docs/.../2026-12-22-band-encoding.md).
python3 spikes/strips1080/model.py DIR"""
import json
from pathlib import Path
import sys

W, H, BLOCK = 1920, 1080, 32
AHEAD, FULL = 8, 8


BEST = {}


def cost(w, h):
    return 0.0765 + w * h / 2.09e6


def cuts(size, n):
    blocks = (size + BLOCK - 1) // BLOCK
    at, out = 0, []
    for i in range(n):
        to = at + (blocks // n + (i < blocks % n)) * BLOCK
        out.append((at, min(to, size)))
        at = to
    return out


def pictures(path):
    for line in path.read_text().splitlines():
        at, listed, rows, grid = line.split(" ")
        yield int(at), listed == "1", [c == "1" for c in rows], [int(x, 16) for x in grid.split(",")]


def coded(shot, dirty, cells):
    """[(whole pictures' ms, cells' ms by cell, key)] of the pictures, as strip_rule.h chooses: engine ms, and by session."""
    whole, every = cost(W, H), [cost(x1 - x0, y1 - y0) for y0, y1, x0, x1 in cells]
    total, by, parts_in_strips = 0.0, [0.0] * (len(cells) + 1), 0
    gop, starts = 2 * shot["fps"], sorted(shot["chunks"])
    key, part, held, strips, full, cut = None, [], [], False, 0, 0

    def settle():
        nonlocal total, held, parts_in_strips, best, run
        for changed in held:
            run[0] += whole
            run[1] += sum(every[i] for i in changed)
        for changed in held:
            if strips:
                parts_in_strips += 1
                for i in changed:
                    by[i] += every[i]
                    total += every[i]
            else:
                by[-1] += whole
                total += whole
        held = []

    choosing = known = False
    best, run = 0.0, [0.0, 0.0]
    seen = [0.0, 0.0]
    for at, listed, changed in dirty:
        new = False
        while cut < len(starts) and starts[cut] <= at:
            cut, new = cut + 1, True
        restart = strips and not choosing and full >= FULL
        if new or key is None or at - key >= gop or restart:
            if choosing:
                strips = 10 * seen[0] < 7 * seen[1]
            settle()
            best, run = best + min(run), [0.0, 0.0]
            key, choosing, strips, full, seen = at, listed, False, 0, [0.0, 0.0]
            held = [range(len(cells))]
            if not choosing:
                settle()
            continue
        if not listed:
            changed = range(len(cells))
        c = sum(every[i] for i in changed)
        full = full + 1 if 4 * c > 3 * sum(every) else 0 if c else full
        if choosing:
            seen[0] += c
            seen[1] += whole if c else 0
        held.append(changed)
        if not choosing or len(held) > AHEAD:
            if choosing:
                strips, choosing = 10 * seen[0] < 7 * seen[1], False
            settle()
    if choosing:
        strips = 10 * seen[0] < 7 * seen[1]
    settle()
    BEST[len(cells)] = BEST.get(len(cells), 0.0) + best + min(run)
    return total, max(by), parts_in_strips


def main():
    options = [("2", 2, 1), ("3", 3, 1), ("4", 4, 1), ("6", 6, 1), ("8", 8, 1)]
    grids = [("4x2", 4, 2), ("4x4", 4, 4), ("8x2", 8, 2), ("6x3", 6, 3)]
    subjects = {}
    print("shot frames pictures listed% rows%(lists) rows%(pixels) area%(pixels) | whole ms, two sessions | times faster by strips from the lists "
          + " ".join(o[0] for o in options) + " | from pixels: 4 8 " + " ".join(g[0] for g in grids) + " | one stream of 4, 8 (slowest session)")
    for file in sorted(Path(sys.argv[1]).glob("*/shot.json"), key=lambda f: (json.loads(f.read_text())["subject"], f.parent.name)):
        shot = json.loads(file.read_text())
        P = list(pictures(file.with_name("rows")))
        base = len(P) * cost(W, H) / 2
        bands = len(P[0][2])
        ts = subjects.setdefault(shot["subject"], dict(frames=0, base=0.0, by={}))
        ts["frames"] += shot["frames"]
        ts["base"] += base
        said = []

        def run(name, ny, nx, source):
            cells = [(y0, y1, x0, x1) for y0, y1 in cuts(H, ny) for x0, x1 in cuts(W, nx)]
            masks = [(range(y0 // 16, (y1 + 15) // 16), sum(1 << c for c in range(x0 // 64, (x1 + 63) // 64))) for y0, y1, x0, x1 in cells]
            dirty = [(at, listed or source == "pixels",
                      [i for i, (bs, m) in enumerate(masks) if any((rows[b] if source == "lists" else grid[b] & m) for b in bs)])
                     for at, listed, rows, grid in P]
            total, slowest, n = coded(shot, dirty, cells)
            ts["by"][source, name] = ts["by"].get((source, name), 0.0) + total / 2
            return total / 2, slowest, n
        lists = [run(*o, "lists") for o in options]
        pix = [run(n, a, b, "pixels") for n, a, b in [("4", 4, 1), ("8", 8, 1), *grids]]
        n = max(len(P) - 1, 1)
        rows_l = sum(sum(r) for _, _, r, _ in P[1:]) / n / bands
        rows_p = sum(sum(bool(g) for g in gs) for *_, gs in P[1:]) / n / bands
        area = sum(sum(g.bit_count() for g in gs) for *_, gs in P[1:]) / n / bands / 30
        print(f"{shot['name']} {shot['frames']} {len(P)} {100 * sum(p[1] for p in P) / len(P):.0f} {100 * rows_l:.0f} {100 * rows_p:.0f} {100 * area:.0f} | {base:.0f} | "
              + " ".join(f"{base / t:.2f}" for t, *_ in lists) + " | " + " ".join(f"{base / t:.2f}" for t, *_ in pix)
              + f" | {base / max(lists[2][0], lists[2][1]):.2f} {base / max(lists[4][0], lists[4][1]):.2f}", flush=True)
    for name, s in subjects.items():
        k = 18000 / s["frames"] / 1000
        print(f"{name}: five minutes in whole pictures, two sessions: {s['base'] * k:.1f} s; " + ", ".join(
            f"{'/'.join(o)} {t * k:.1f} s ({s['base'] / t:.2f}x)" for o, t in s["by"].items()))
    print("the best choice for each key frame's part, all shots, ms by cells (lists and pixels together):", {n: round(t / 2) for n, t in BEST.items()})


if __name__ == "__main__":
    main()
