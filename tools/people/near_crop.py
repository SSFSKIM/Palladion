"""`near_crop.py <picture> <out.png> [size]`: the head and the shoulders of a whole figure cut out of its picture, as what a drawer follows for a near one:
of a whole figure it follows the distance as well."""
import sys

import numpy as np
from PIL import Image

import seen as S
import wrap as W

im = Image.open(sys.argv[1]).convert("RGB")
xy = S.found(np.asarray(im), "face")
if xy is None:
    sys.exit("no face is seen in the picture")
low, high = xy[W.OVAL].min(0), xy[W.OVAL].max(0)
side = float((sys.argv[3:] or [2.15])[0]) * max(high[1] - low[1], 1.15 * (high[0] - low[0]))
x, y = (low[0] + high[0]) / 2, low[1] * .42 + high[1] * .58
box = [x - side / 2, y - side / 2, x + side / 2, y + side / 2]
page = Image.new("RGB", (im.width + 2 * int(side), im.height + 2 * int(side)), im.getpixel((4, 4)))
page.paste(im, (int(side), int(side)))
page.crop([int(b + int(side)) for b in box]).resize((1024, 1024), Image.LANCZOS).save(sys.argv[2])
print(f"a face of {high[1] - low[1]:.0f} pixels, cut to {side:.0f}")
