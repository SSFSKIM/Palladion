"""Recheck consecutive brightness maps. No frame contributes to any other estimate.

Run: fit_change.py MAPS SCENE FIRST COUNT N [OUT]. OUT writes panels
in reading order: unfiltered, own base, known base, reference.
"""

import sys
from pathlib import Path

import numpy as np


def shot(folder, name, first, count, n, out):
    ids = [f"{name}-{j}" for j in range(first, first + count)]

    def stack(suffix):
        return np.stack([np.load(folder / f"{i}-{suffix}.pic.npy", allow_pickle=False) for i in ids]).astype("f")

    ref = stack("ref")
    panels = []
    for k in ("raw", "own", "known", "known2", "looks"):
        suffix = f"s1-{n}-{k}"
        if not all((folder / f"{i}-{suffix}.pic.npy").exists() for i in ids):
            print(name, n, k, "not complete")
            continue
        frames = stack(suffix)
        if k in ("raw", "own", "known"):
            panels.append(frames)
        error = frames - ref
        change = np.diff(error, axis=0)
        d = change[:, :536].reshape(count - 1, 67, 8, 120, 8).mean((2, 4))
        print(
            name,
            n,
            k,
            "change RMS / p99 / p999",
            round(float(np.sqrt(np.mean(d * d))), 3),
            *np.round(np.quantile(abs(d), [0.99, 0.999]), 3),
        )
    if out:
        from PIL import Image, ImageDraw, ImageFont

        assert len(panels) == 3
        out.mkdir(exist_ok=True, parents=True)
        for scene, a, b, c, d in zip(ids, *panels, ref):
            h, w = a.shape
            sheet = Image.new("L", (2 * w, 2 * (h + 36)), 22)
            draw = ImageDraw.Draw(sheet)
            font = ImageFont.load_default(size=18)
            labels = [
                f"Paired, {n} paths   /   unfiltered",
                "Same paths   /   fitted, traced base",
                "Same paths   /   fitted, ideal base",
                f"Reference   /   frame {scene.rsplit('-', 1)[1]}",
            ]
            for i, image in enumerate((a, b, c, d)):
                x, y = i % 2 * w, i // 2 * (h + 36)
                draw.text((x + 12, y + 7), labels[i], fill=242, font=font)
                sheet.paste(Image.fromarray(image.clip(0, 255).round().astype("uint8")), (x, y + 36))
            sheet.save(out / f"{scene}-{n}.png", compress_level=1)


if __name__ == "__main__":
    folder, name, start, count, n, *out = sys.argv[1:]
    shot(Path(folder), name, int(start), int(count), int(n), Path(out[0]) if out else None)
