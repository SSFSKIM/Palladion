"""What strips cut into columns would cost the encoder, from the trial's dumps (c12/n4-columns-trial, PLD_CELL_DUMP): which
places of 128x16 px each picture changes. python3 spikes/engines/cells.py DIR   (DIR/<shot>.cells)
A session's picture costs an engine 160,000 px more than its own; a whole one, split over two engines, twice that."""
import sys
from pathlib import Path

W, H, BLOCK, FIXED, GOP, AHEAD = 1920, 1080, 32, 160000, 120, 8
RATE = 2.09e6  # px a millisecond


def cuts(size, n, block):
    blocks = (size + block - 1) // block
    at, out = 0, []
    for i in range(n):
        to = min(at + (blocks // n + (i < blocks % n)) * block, size)
        out.append((at, to))
        at = to
    return out


def layout(rows, columns):
    cells = []
    for y0, y1 in cuts(H, rows, BLOCK):
        for x0, x1 in cuts(W, columns, 128):
            bits = sum(1 << b for b in range(x0 // 128, (x1 + 127) // 128))
            cells.append((range(y0 // 16, (y1 + 15) // 16), bits, FIXED + (x1 - x0) * (y1 - y0)))
    return cells


WHOLE = 2 * FIXED + W * H
LAYOUTS = {f"{r}x{c}": layout(r, c) for r, c in ((8, 1), (8, 2), (4, 2), (4, 4), (8, 4), (6, 3), (16, 1), (1, 8))}


def pictures(path):
    for line in path.read_text().splitlines():
        sink, first, count, cut, masks = line.split(" ")
        yield sink, int(first), int(count), cut == "1", [int(m, 16) for m in masks.rstrip(",").split(",")]


def parts(path):
    """The stream's parts between key frames, each a list of pictures' masks."""
    streams = {}
    for sink, first, count, cut, masks in pictures(path):
        of = streams.setdefault(sink, [])
        if not of or cut or first - of[-1][0] >= GOP:
            of.append((first, []))
        if any(masks):
            of[-1][1].append(masks)
    return [p for of in streams.values() for _, p in of]


def cost(masks, cells):
    return sum(c for bands, bits, c in cells if any(masks[b] & bits for b in bands))


total = {}
print("shot, pictures, % of places changed | seconds of two engines: whole pictures |", " ".join(LAYOUTS), "(the better of whole and cells, for each part, as known afterwards) | the best of all layouts | chosen from 8 pictures ahead: 8x1, best of all")
for file in sorted(Path(sys.argv[1]).glob("*.cells")):
    ps = parts(file)
    n = sum(map(len, ps))
    area = sum(bin(m).count("1") for p in ps for k in p[1:] for m in k) / max(sum(len(p) - 1 for p in ps), 1) / (68 * 15)
    whole = n * WHOLE
    best = dict.fromkeys(LAYOUTS, 0)
    every = ahead1 = aheadall = 0
    for p in ps:
        each = {}
        for name, cells in LAYOUTS.items():
            full = sum(c for *_, c in cells)
            costs = [full] + [cost(k, cells) for k in p[1:]]
            each[name] = (sum(costs), sum(costs[1:1 + AHEAD]))
            best[name] += min(each[name][0], len(p) * WHOLE)
        every += min(len(p) * WHOLE, *(c for c, _ in each.values()))
        seen = min(len(p) - 1, AHEAD) * WHOLE
        ahead1 += each["8x1"][0] if each["8x1"][1] < .85 * seen else len(p) * WHOLE
        pick = min(each, key=lambda k: each[k][1])
        aheadall += each[pick][0] if each[pick][1] < .85 * seen else len(p) * WHOLE
    s = lambda x: f"{x / RATE / 2000:.2f}"
    row = [whole, *best.values(), every, ahead1, aheadall]
    for i, x in enumerate(row):
        total[i] = total.get(i, 0) + x
    print(f"{file.stem} {n} {100 * area:.0f}% | {s(whole)} |", " ".join(s(x) for x in best.values()), "|", s(every), "|", s(ahead1), s(aheadall))
print("all |", " ".join(f"{x / RATE / 2000:.2f}" for x in total.values()))
