# Volume: how much does a six-face control leave out?

**Almost the same number of changing frames, very different work.**
Take the same 911 positions of the [mechanism](../../panel/volume.md)
and [complete adaptation](scene.py) of the determinant lesson.
The one-step mechanism has 757 whole-frame key runs; the full port
has 754. But the mechanism's overlay is always empty. The port changes
its overlay at 362 boundaries, including **five** where neither the
view nor Tier 1 changes. It adds a matrix, formulas, digit morphs and a
caption, a perspective camera with the release's pauses, tube strokes,
axes and highlights. This is not an isolated cost of the overlay.

[CPU results](keys.json), Linux x86-64, SDK `9225bfed0`, schema 34.
Numbers are consecutive equal-key runs, including the first position.
One or eight shutter steps at 30 Hz. A view change can also change
the Tier-1 key: these columns are not independent costs or pictures.

| Positions | Steps | Frame | View | Tier 1 | Overlay |
|---|---:|---:|---:|---:|---:|
| Mechanism, orbit + deformation [162, 1073) | 1 or 8 | 757 | 757 | 757 | 1 |
| Port, same window | 1 | 754 | 742 | 749 | 363 |
| Port, same window | 8 | 756 | 756 | 756 | 366 |
| Entire port, all 1,103 | 1 | 942 | 855 | 937 | 474 |
| Entire port, all 1,103 | 8 | 946 | 873 | 944 | 479 |

The edit strengthens the green base, including its tint compensation.
At both settings it changes **only Tier 1** at 511–797 inclusive.
The revision has 285 new distinct keys at one step and 287 at eight.
This checks the scope of the edit, not how many pixels are visible
or how much time a layer cache would save.

The shot fills the [camera slot](../../panel/manifest.json) but shares
its development chapter with `area_scale` and `row_swap`. The mechanism
is not another origin either. No GPU, encoding or visual parity claim.
See the [reference and limitations](source.json), particularly
transparency, stroke geometry and painter order. After the
[library setup](../README.md), from the repository root:

```sh
tools/env python3 -B -m perf.c11.panel.volume_compare
tools/env python3 -B perf/c11/panel/volume.py
tools/env python3 -B perf/c11/suite.py --edits volume
```
