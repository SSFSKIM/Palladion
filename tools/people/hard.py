"""Hard poses, turned once round, and a count of what breaks: `hard.py <out> <figure folder>...`.

Counted are the places, on pictures of 900 pixels from twelve sides, where skin that is covered at rest shows by itself in the middle of cloth or hair
("through"), and where one looks at the inner side of the skin ("open"); and the triangles that a pose draws out to more than three times their length
("drawn"): a web in an armpit, a collar that hangs on the head. An arm that a sleeve lays bare is no fault: skin that hangs together with skin
that was seen at rest isn't counted. Written are `<out>/<name>.jpg`, each pose from its worst side with the faults in red, and `<out>/count.json`."""
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.ndimage import label

import palladion as P
import seen as S
import skin

LEAST, SIZE, SIDES = 4, 900, range(0, 360, 30)


def poses(t, a):
    """The hard ones, for a figure `t` tall whose arms are `a` long."""
    top = .80 * t
    return {
        "stands": {},
        "arms up": {"right hand": {"at": (-.12 * t, -.03 * t, top + .93 * a)}, "left hand": {"at": (.12 * t, -.03 * t, top + .93 * a)}},
        "arms aside": {"right hand": {"at": (-.10 * t - .95 * a, 0, top)}, "left hand": {"at": (.10 * t + .95 * a, 0, top)}},
        "looks left": {"head": {"turn": .95}}, "looks right": {"head": {"turn": -.95}},
        "looks up": {"head": {"nod": .55}}, "looks down": {"head": {"nod": -.6}},
        "bows": {"head": {"nod": -.65, "turn": .5}},
        "bends": {"chest": {"nod": -.7}, "hips": {"nod": -.6}},
        "reaches": {"chest": {"nod": -.5}, "hips": {"nod": -.35}, "left hand": {"at": (.08 * t, -.95 * a - .10 * t, top - .10 * t)}},
        "sits": {"hips": {"shift": (0, .10 * t, -.23 * t)}},
        "arms crossed": {"right hand": {"at": (.09 * t, -.13 * t, .68 * t)}, "left hand": {"at": (-.09 * t, -.15 * t, .66 * t)}},
    }


def looked(meshes, points, turn, middle, wide):
    ms = []
    for k, m in meshes.items():
        m.P = points[k]
        ms.append(m)
    v = S.View(ms, middle, wide, size=SIZE, turn=turn, light=.35)
    on = v.tri >= 0
    t = np.maximum(v.tri, 0)
    A, B, C = (v.P[v.T[t, i]] @ v.R.T for i in range(3))
    n = np.cross(B - A, C - A)
    return v, on, t, on & (n[:, 1] > 0)  # the last: seen from behind


def main():
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    count = {}
    for folder in sys.argv[2:]:
        fig, name = P.Figure(str(Path(folder).resolve())).plain, Path(folder).name
        meshes = {k: m for k, m in skin.read(folder)[0].items() if not k.startswith(("cornea", "lashes"))}
        order, first = list(meshes), np.r_[0, np.cumsum([len(S.triangles(m)[0]) for m in meshes.values()])]
        of = np.concatenate([np.full(b - a, k in ("face", "neck", "scalp", "hand.L", "hand.R")) for k, a, b in zip(order, first, first[1:])])
        t = float(max(m.P[:, 2].max() for m in meshes.values()))
        j = np.load(Path(folder) / "joints.npz", allow_pickle=True)
        J = dict(zip(map(str, j["names"]), j["at"]))
        arm = float(np.linalg.norm(J["upperarm01.L"] - J["lowerarm01.L"]) + np.linalg.norm(J["lowerarm01.L"] - J["wrist.L"]))
        T_ = np.concatenate([S.triangles(m)[0] + n for m, n in zip(meshes.values(), np.r_[0, np.cumsum([len(m.P) for m in meshes.values()])])])
        long = lambda X: np.max([np.linalg.norm(X[T_[:, i]] - X[T_[:, i - 1]], axis=1) for i in range(3)], 0)  # noqa: E731
        seen, rows, pages, was = np.zeros(len(of), bool), {}, [], long(np.concatenate([m.P for m in meshes.values()]))
        for pose, says in poses(t, arm).items():
            try:
                state = fig.state(says)
            except Exception as e:  # a goal out of its reach
                print(name, pose, repr(e)[:200], flush=True)
                continue
            points = {k: fig.file.skins.points(k, state, "cage")[0] for k in order}
            X = np.concatenate(list(points.values()))
            lo, hi = X.min(0), X.max(0)
            mid, wide = (lo + hi) / 2, 1.06 * max(hi[2] - lo[2], np.linalg.norm((hi - lo)[:2]))
            worst, many, now = None, np.zeros(4, int), long(X)
            drawn = (now > 3 * was) & (now > .012 * t)
            for turn in SIDES:
                v, on, tri, back = looked(meshes, points, turn, mid, wide)
                if pose == "stands":
                    seen[np.unique(tri[on])] = True
                    if turn != SIDES[-1]:
                        continue
                    # what lies next to a seen place is seen as well
                    T = np.concatenate([S.triangles(meshes[k])[0] + a for k, a in zip(order, np.r_[0, np.cumsum([len(meshes[k].P) for k in order])])])
                    near = np.zeros(T.max() + 1, bool)
                    for _ in range(3):
                        near[T[seen]] = True
                        seen = near[T].any(1)
                    continue
                bare = (on & of[tri]).reshape(SIZE, SIZE)
                lot, n = label(bare)
                ok = np.zeros(n + 1, bool)
                ok[np.unique(lot[(on & of[tri] & seen[tri]).reshape(SIZE, SIZE)])] = True
                big = np.bincount(lot.ravel(), minlength=n + 1) >= LEAST
                big[0] = False
                through = (big & ~ok)[lot]
                open_, m = label((back & of[tri]).reshape(SIZE, SIZE))
                far = np.bincount(open_.ravel(), minlength=m + 1) >= LEAST
                far[0] = False
                hole = far[open_]
                a = np.array([(big & ~ok).sum(), through.sum(), far.sum(), hole.sum()])
                many += a
                if worst is None or a[1] + a[3] > worst[0]:
                    im = v.picture.copy()
                    im[through | hole] = (255, 0, 0)
                    im[(on & drawn[tri]).reshape(SIZE, SIZE)] = (255, 0, 255)
                    worst = a[1] + a[3], im, turn
            if worst is not None:
                rows[pose] = dict(through=int(many[0]), through_pixels=int(many[1]), open=int(many[2]), open_pixels=int(many[3]), drawn=int(drawn.sum()))
                pages.append(np.asarray(Image.fromarray(worst[1]).resize((450, 450), Image.LANCZOS)))
        while len(pages) % 5:
            pages.append(np.full((450, 450, 3), 150, np.uint8))
        Image.fromarray(np.concatenate([np.concatenate(pages[i:i + 5], 1) for i in range(0, len(pages), 5)])).save(out / f"{name}.jpg", quality=88)
        count[name] = rows
        print(name, "through", sum(r["through"] for r in rows.values()), "in", sum(r["through_pixels"] for r in rows.values()), "pixels, open", sum(r["open"] for r in rows.values()), "in", sum(r["open_pixels"] for r in rows.values()),
"drawn", sum(r["drawn"] for r in rows.values()),
              {k: (r["through"], r["open"], r["drawn"]) for k, r in rows.items()}, flush=True)
        (out / "count.json").write_text(json.dumps(count, indent=1))


if __name__ == "__main__":
    main()
