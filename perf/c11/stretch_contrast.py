#!/usr/bin/env python3
"""From which contrast on does a viewer see that edges are drawn from four places in a pixel? For stretch.md.

    ~/.local/share/palladion-c11-stretch/venv/bin/python perf/c11/stretch_contrast.py    # a few minutes on any machine

Slanted edges, and lines a pixel and a third of a pixel wide, creep by a fifth of a pixel a frame. Each is drawn from four places and from 256, in greys whose lightness
(OKLab times 100) differs by so much, and scored as stretch.py scores a place. Down: the lightness of the darker side, with its code of 255. Across: the contrast."""
import numpy as np

import stretch

N, FPS = 16, 60
FOUR = [(.375, .125), (.875, .375), (.125, .625), (.625, .875)]
MANY = [((i+.5)/16, (j+.5)/16) for i in range(16) for j in range(16)]
WIDTHS = {"Edges": 9, "Lines a pixel wide": 1, "Lines of a third of a pixel": 1/3}
CONTRASTS = (8, 16, 24, 32, 48)


def covered(width, places):
    """The share of each pixel that stripes of this width cover, 18 pixels apart, in N frames."""
    y, x = np.mgrid[:stretch.TILE, :stretch.TILE].astype(float)
    return np.stack([sum(((x+a+.21*t)*.94+(y+b)*.33) % 18 < width for a, b in places)/len(places) for t in range(N)])


def code(light):
    return 255*np.where(light <= .0031308, 12.92*light, 1.055*np.maximum(light, 1e-9)**(1/2.4)-.055)


def main():
    score = stretch.viewer(FPS)
    for name, width in WIDTHS.items():
        four, many = (covered(width, places) for places in (FOUR, MANY))
        print(f"\n| {name} | " + " | ".join(map(str, CONTRASTS)) + " |\n|---|" + "---:|"*len(CONTRASTS))
        for dark in (0, 10, 20, 45, 60):
            grey = lambda share, contrast: np.repeat(code((dark/100)**3+(((dark+contrast)/100)**3-(dark/100)**3)*share)[..., None], 3, -1)
            cells = [f"{score(grey(four, c), grey(many, c)):.2f}" if dark+c <= 100 else "–" for c in CONTRASTS]
            print(f"| {dark} ({float(code(np.array((dark/100)**3))):.0f}) | " + " | ".join(cells) + " |", flush=True)


if __name__ == "__main__":
    main()
