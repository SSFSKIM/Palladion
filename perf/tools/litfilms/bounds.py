"""Study 16: what each form would cost, by the measured passes and the counts.   python3 bounds.py COUNTS_DIR   (kept-FILM.counts.json)

ms a frame at the film's clock. What is assumed and not measured is written beside its number."""
import json, sys

FILMS = ["down_landscape", "lens_aperture", "before_play", "after_rain", "saddle", "hub_gear", "reading_room", "container_port"]
T = {  # measured: section 1 of the study's page
    "lamps": [2.5, 2.6, 8.9, 3.8, 1.1, 9.1, 13.7, 4.7], "sky": [3.6, 4.0, 6.3, 10.2, 3.0, 7.5, 0, 4.2], "keys": [.2, .4, 1.3, .7, .2, .3, 0, .9],
    "rays": [1.1, .3, 1.6, .9, .5, .9, .6, .7], "materials": [3.2, .6, 1.6, 2.5, 3.0, 0, 1.4, 2.7], "shading": [1.1, 1.5, 2.0, 1.4, .9, 3.1, 1.9, 1.4],
    "surfaces": [2.9, 1.2, 1.6, 1.8, 1.1, 1.9, 2.0, 1.1], "blur": [.9, 2.7, 1.8, 1.7, 1.4, 5.2, 2.6, .9], "2D": [0, .2, 0, 0, 2.3, 3.4, 0, 0],
    "effects": [.3, 0, .4, .2, .2, 0, 1.2, .3], "rest": [.2, .3, .2, .4, .4, .4, .4, .4]}
ONE = {"lamps": .92, "sky": .85, "materials": .91, "shading": .76, "surfaces": .68, "blur": .79}  # measured: the first view's part, by the view's place in the frame
READ, FOLD, FINE, SMALL = .5, .9, 2., .3  # assumed: reading two keys; the fold that asks the keys itself; a key's light beside a frame's; what small dispatches cost at least
# What a fresh pixel costs beside one of a whole view. First assumed to be 1.5. Measured since with today's kernels, in the trial of
# form B (section 3 of the page): of the lamps, of the sky, of materials and shading.
MEASURED = {"lamps": [3.3, 4.7, 2.1, 3.4, 3.9, 2.8, 2.2, 4.2], "sky": [5.2, 5.4, 2.8, 4.0, 3.6, 3.7, 0, 5.9], "colour": [2.1, 3.7, 1.5, 2.2, 2.0, 1.8, 1.8, 2.6]}
def fresh_cost(i, part, share, hoped): return min(share * (1.5 if hoped else MEASURED[part][i]), 1)

def form(i, count, which, hoped):
    c = lambda k: count[k]
    one = {k: v[i] * ONE.get(k, 1) for k, v in T.items()}
    one["materials"] *= .5  # its surface found once
    name = "light" if which == "A" else "whole"
    fresh = c(f"{name}: by itself, fresh") + c(f"{name}: by itself, at 2")
    if which != "A": fresh += .5 * c("more than one surface")
    n8 = 1 - c(f"{name}: tiles, at 32") - c(f"{name}: tiles, at 16"); n4 = n8 - c(f"{name}: tiles, at 8")
    light = one["lamps"] + one["sky"]
    turns = (1 + n8 + 2 * n4) / 16
    colour = one["materials"] + one["shading"]
    same = one["2D"] + one["effects"] + one["rest"]
    if which == "A":
        frame = one["surfaces"] + colour + one["blur"] + same + READ
        new, key = sum(fresh_cost(i, k, fresh, hoped) * one[k] for k in ("lamps", "sky")) + SMALL, turns * (FINE * light + one["surfaces"])
    else:
        frame = (one["surfaces"] + one["blur"] + READ if which == "B" else .6 * one["surfaces"] + FOLD + max(T["blur"][i] - 1.5, 0) * .5) + same
        new, key = sum(fresh_cost(i, k, fresh, hoped) * one[k] for k in ("lamps", "sky")) + fresh_cost(i, "colour", fresh, hoped) * colour + SMALL, turns * (FINE * light + colour + one["surfaces"])
    return frame + one["rays"] * .7, new, key

if __name__ == "__main__":
    counts = {}
    for f in FILMS: counts.update(json.load(open(f"{sys.argv[1]}/kept-{f}.counts.json")))
    print("| ms a frame | " + " | ".join(FILMS) + " | mean |\n|---|" + "---:|" * 9)
    def row(n, v): print(f"| {n} | " + " | ".join(f"{x:.1f}" for x in v) + f" | {sum(v) / 8:.1f} |")
    row("Today", [sum(v[i] for v in T.values()) for i in range(8)])
    row("One view, a surface found once", [sum(v[i] * ONE.get(k, 1) * (.5 if k == "materials" else 1) for k, v in T.items()) for i in range(8)])
    for hoped in (False, True):
        for w in "ABC":
            parts = [form(i, counts[f], w, hoped) for i, f in enumerate(FILMS)]
            say = "a fresh pixel at 1.5, which no kernel does yet" if hoped else "fresh pixels at today's measured price"
            for n, k in (("the frame", 0), ("fresh", 1), ("the keys, spread", 2)): row(f"{w}: {n}", [p[k] for p in parts])
            row(f"**{w}**, {say}", [sum(p) for p in parts])
