# A reversed trim range: the release's frames and the engine's, under three caps (C3 V1)

The rule (schema owner's wording): after the clamp, where TrimEnd < TrimStart, the path is drawn and read as at
TrimEnd = TrimStart; NaN stays empty. These runs settle what that does to ink under each cap style.

All runs used one shape: a Line (-3, -1) to (2, 1), stroke width 20, revealed by `Create(linear, 1 s)` at 60 fps,
1920x1080. The lit pixels are those with any channel above 8.

- `release_t5_caps.py` / `.out`: Manim CE 0.20.1. The line is cut by hand to its proportion [0.25, 1]
  (`pointwise_become_partial`) and then revealed, under BUTT, ROUND and SQUARE caps. At alpha 0 (frame 0), whose
  partial is equal ends at the cut's start, ROUND draws a dot (608 pixels, box x 710..737, y 594..620). BUTT and
  SQUARE draw nothing.
- `engine_t5_caps.py`, with `.base.out` and `.head.out`: the engine, with `trim_start = 0.25` set on the node and
  then `Create`, which moves the end over the whole line and keeps the author's start. Frames 0 to 14 are the
  reversed range. Each frame is compared with the release's frame of the same index. The base used a build of
  b2ec0fa02, whose `compute` is trunk's; the head used c3/v1-reversed at 13551533b.
  - **Base:** frames 0 to 14 draw nothing under every cap. Under ROUND the dot first appears at frame 15 (equal
    ends).
  - **Head, ROUND:** frames 0 to 15 draw the dot at TrimStart, 610 pixels in the release's frame-0 box. Frame 0
    matches the release: 1 pixel above 8 codes, largest difference 11. On frames 1 to 14 the dot is the start cap
    of the release's growing stroke.
  - **Head, BUTT and SQUARE:** every frame is unchanged from the base.
  - **From frame 1 on:** both rules differ from the release (about 3,800 pixels at frame 15, about 400 at
    frame 59). That difference is the reveal's own rule for an authored start, which no release construct
    translates; it is not this head's.

Run on the Linux CPU host, with tools/env's Python and the tree's own build:
`python3 -B engine_t5_caps.py <tree> <release frames dir> <out> <label>`. The release script runs under the
pinned Manim: `python -I -B release_t5_caps.py <out>`.
