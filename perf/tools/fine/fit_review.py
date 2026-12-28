"""Make three owner-review plates from the wide-fit brightness maps."""

import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont


def plate(root, folder, name):
    def picture(stem):
        x = np.load(root / f"{name}-{stem}.pic.npy", allow_pickle=False)
        assert x.shape == (540, 960) and np.isfinite(x).all()
        return Image.fromarray(x.clip(0, 255).round().astype("uint8"))

    images = [picture("s1-64-raw"), picture("s1-64-own"), picture("ref")]
    w, h = images[0].size
    panel = Image.new("L", (3 * w, h + 52), 22)
    draw = ImageDraw.Draw(panel)
    font = ImageFont.load_default(size=21)
    for i, (description, x) in enumerate(
        zip(
            [
                "64 paths   /   unfiltered",
                "64 paths   /   shared, traced base",
                "Reference   /   two independent 4,096-path records",
            ],
            images,
        )
    ):
        draw.text((i * w + 16, 13), description, fill=242, font=font)
        panel.paste(x, (w * i, 52))
    panel.save(folder / f"{name}.png", compress_level=3)


if __name__ == "__main__":
    root, folder = map(Path, sys.argv[1:])
    folder.mkdir(exist_ok=True, parents=True)
    for name in ("container_port_ne-700", "drawn_and_strange_ne-200", "music_ne-157"):
        plate(root, folder, name)
