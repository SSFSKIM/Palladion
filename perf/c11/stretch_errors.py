#!/usr/bin/env python3
"""How large may an error be before a viewer notices? Made-up errors of ten kinds on a picture that moves, for stretch.md's table.

    ~/.local/share/palladion-c11-stretch/venv/bin/python perf/c11/stretch_errors.py [--score 9.75] [--night] [--encoded]

The picture is wide, with soft shades and hard edges, and goes by at two pixels a frame, so an error can lie on it or stand on the screen.
Each kind is made as large as the score allows, with the eye at rest or going along, whichever sees it sooner. `--night` has the picture between 4 and 30 codes,
as a dark room's walls are, on a screen in the dark. `--encoded` sends both through the encoder of a finished video first (HEVC, 10 bits, quantizer 21, for colour 15)."""
import argparse
import subprocess

import numpy as np
from scipy.ndimage import gaussian_filter

import stretch

W, H, N, PAN, FPS = 480, 270, 24, 2, 60
WIDE = W+PAN*N


def world(places):
    """The wide picture as the mean over `places` in a pixel: bars five pixels wide and discs on soft shades."""
    y, x = np.mgrid[:H, :WIDE].astype(float)
    r = np.random.default_rng(3)
    discs = [(r.uniform(0, WIDE), r.uniform(0, H), r.uniform(8, 40), r.uniform(40, 220, 3)) for _ in range(22)]
    out = np.zeros((H, WIDE, 3))
    for a, b in places:
        px, py = x+a, y+b
        c = np.stack([90+40*np.sin(px/60)+20*np.cos(py/37), 100+30*np.sin(px/80+1), 120+30*np.cos(py/50+px/90)], -1)
        c[((px*.97+py*.24) % 61) < 5] = (225, 215, 190)
        for cx, cy, size, colour in discs:
            inside = (px-cx)**2+(py-cy)**2 < size*size
            c[inside] = colour*(.75+.25*((px-cx)/size)[inside])[:, None]
        out += c
    return out/len(places)


def encoded(video):
    """What a player shows of it: codes of 255 through NVENC with the finished video's settings (cpp/media/include/palladion/media/loop_encoder.h) and back."""
    size = f"{video.shape[2]}x{video.shape[1]}"
    raw = ["-f", "rawvideo", "-pix_fmt", "rgb48le", "-s", size, "-r", str(FPS)]
    matrix = "scale=out_color_matrix=bt709:out_range=tv:flags=accurate_rnd+full_chroma_int"
    pixels = (np.clip(video, 0, 255)*257).round().astype("<u2").tobytes()
    movie = subprocess.run(["ffmpeg", "-nostdin", "-v", "error", *raw, "-i", "-", "-vf", matrix, "-pix_fmt", "p010le", "-c:v", "hevc_nvenc", "-preset", "p1", "-profile:v", "main10",
                            "-rc", "constqp", "-qp", "21", "-qp_cb_offset", "-6", "-qp_cr_offset", "-6", "-bf", "0", "-f", "nut", "-"], input=pixels, stdout=subprocess.PIPE, check=True).stdout
    back = subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-i", "-", "-vf", "scale=in_color_matrix=bt709:in_range=tv:flags=accurate_rnd+full_chroma_int", "-f", "rawvideo",
                           "-pix_fmt", "rgb48le", "-"], input=movie, stdout=subprocess.PIPE, check=True).stdout
    return np.frombuffer(back, "<u2").reshape(video.shape)/257., len(movie)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--score", type=float, default=9.75)
    p.add_argument("--night", action="store_true")
    p.add_argument("--encoded", action="store_true")
    p.add_argument("--only", default="", help="the kinds whose name has this in it")
    a = p.parse_args()
    least = a.score
    rng = np.random.default_rng(7)
    passing = lambda wide: np.stack([wide[:, t*PAN:t*PAN+W] for t in range(N)])
    along = lambda video: np.stack([video[t][:, (N-1-t)*PAN:(N-1-t)*PAN+W-PAN*(N-1)] for t in range(N)])

    def noise(width, soft):
        g = gaussian_filter(rng.standard_normal((H, width)), soft)
        return (g/g.std())[..., None]

    eighths = (np.arange(8)+.5)/8
    truth = world([(a, b) for a in eighths for b in eighths])
    if a.night:
        truth = 4+truth*26/255
    exact, everywhere = passing(truth), np.ones((N, H, W, 1))
    four = world([(.375, .125), (.875, .375), (.125, .625), (.625, .875)])
    four = 4+four*26/255 if a.night else four
    kinds = {
        "Brightness that flickers from frame to frame": everywhere*np.array([1, -1]*(N//2))[:, None, None, None],
        "Brightness that jumps once": everywhere*(np.arange(N) >= N//2)[:, None, None, None],
        "Blotches that stand on the screen": np.stack([noise(W, 5)]*N),
        "Blotches that lie on the surface": passing(noise(WIDE, 5)),
        "Blotches, new ones in every frame": np.stack([noise(W, 5) for _ in range(N)]),
        "Grain that stands on the screen": np.stack([noise(W, 0)]*N),
        "Grain that lies on the surface": passing(noise(WIDE, 0)),
        "Grain, new in every frame": np.stack([noise(W, 0) for _ in range(N)]),
        "A shade that is off, on part of the surface": passing((truth.mean(-1, keepdims=True) > np.median(truth))*1.),
        "Edges from four places in a pixel": passing(four-truth),
    }
    score, lab, none = stretch.viewer(FPS, dark=a.night), 100*stretch.oklab(exact), np.zeros(exact.shape)
    through = encoded if a.encoded else lambda video: (video, 0)
    shown, plain = through(exact)
    if a.encoded:
        print(f"The picture without any error, encoded: {min(score(shown, exact), score(along(shown), along(exact))):.2f}\n")
    print(f"| Seen at {least:g} | codes, RMS | Difference | Its change a frame | Bits it adds |\n|---|---:|---:|---:|---:|")
    for name, error in ((n, e) for n, e in kinds.items() if a.only in n):
        error = error*np.ones(3)

        def seen(size):
            video = through(exact+size*error)[0]
            return min(score(video, exact), score(along(video), along(exact)))
        low, high = 0., 1.
        while seen(high) > least and high < 64:
            low, high = high, 2*high
        for _ in range(6):
            middle = (low+high)/2
            low, high = (middle, high) if seen(middle) > least else (low, middle)
        added = f"{through(exact+low*error)[1]/plain-1:+.0%}" if plain else "–"
        got = stretch.numbers(exact, none, exact+low*error)
        off = 100*stretch.oklab(exact+low*error)-lab
        print(f"| {name}{', over 64 times' if high >= 64 else ''} | {float(((low*error)**2).mean()**.5):.2f} | {stretch.worst_hundredth(off).max():.1f} "
              f"| {got['change']['oklab']['worst']:.1f} | {added} |", flush=True)


if __name__ == "__main__":
    main()
