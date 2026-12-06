#!/usr/bin/env python3
"""Paint one frame of capture.json.gz with pycairo (independent of Manim) for a visual check.

  python paint_dump.py capture.json.gz <scene frame index> out.png
"""
import gzip
import json
import sys

import cairo

d = json.load(gzip.open(sys.argv[1], "rt"))
want = int(sys.argv[2])
fr = next(f for f in d["frames"] if f["frame"] == want)
W, H = d["canvas"]
surf = cairo.ImageSurface(cairo.FORMAT_ARGB32, W, H)
ctx = cairo.Context(surf)
r, g, b, a = d["background_rgba"]
ctx.set_source_rgba(r / 255, g / 255, b / 255, a / 255)
ctx.paint()
JOIN = {"miter": cairo.LINE_JOIN_MITER, "round": cairo.LINE_JOIN_ROUND, "bevel": cairo.LINE_JOIN_BEVEL}
CAP = {"butt": cairo.LINE_CAP_BUTT, "round": cairo.LINE_CAP_ROUND, "square": cairo.LINE_CAP_SQUARE}
for it in fr["items"]:
    ctx.new_path()
    for sp, closed in zip(it["subpaths"], it["closed"]):
        ctx.move_to(sp[0], sp[1])
        for i in range(2, len(sp), 6):
            ctx.curve_to(*sp[i:i + 6])
        if closed:
            ctx.close_path()
    if "rgba" in it:
        c = it["rgba"]
        ctx.set_source_rgba(c[0] / 255, c[1] / 255, c[2] / 255, c[3] / 255)
    else:
        gr = it["gradient"]
        pat = cairo.LinearGradient(gr["x0"], gr["y0"], gr["x1"], gr["y1"])
        for o, c in gr["stops"]:
            pat.add_color_stop_rgba(o, c[0] / 255, c[1] / 255, c[2] / 255, c[3] / 255)
        ctx.set_source(pat)
    if it["kind"] == "fill":
        ctx.set_fill_rule(cairo.FILL_RULE_EVEN_ODD if it.get("fill_rule") == "evenodd" else cairo.FILL_RULE_WINDING)
        ctx.fill()
    else:
        ctx.set_line_width(it["width"])
        ctx.set_line_join(JOIN[it.get("join", d["stroke_join"])])
        ctx.set_line_cap(CAP[it.get("cap", d["stroke_cap"])])
        ctx.stroke()
surf.write_to_png(sys.argv[3])
print(f"frame {want}: {len(fr['items'])} items")
