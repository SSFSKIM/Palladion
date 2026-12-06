# S1 workloads

Builds the replayable PDL display lists every S1 candidate renders (format: `../common/PDL-FORMAT.md`)
into `../data/`, each `.pdl` with a `.pdl.json` sidecar (sources, licences, counts, frame range,
render presets 1080p s=1 / 4K s=2) and a frame-0 preview in `../data/previews/`.

## Rebuild

```
./build.sh
```

Fetches the pinned art (`sources/fetch.sh`, checksum-verified, into
`~/.local/share/palladion-spikes/s1-sources/`), runs `cargo run --release -- all`, then loads every
file with `../common/pdl.py` (including a byte-identical re-serialisation through its writer) and
with `../common/pdl.h` (`tools/check_pdl.cpp`). Needs Rust, Python 3, a C++17 compiler and the
`typst` CLI 0.15.1 (`brew install typst`). Single pieces: `cargo run --release -- fixtures|math|manim|illus`;
`cargo run --release -- preview <file.pdl> <frame> <scale> <out.png>` renders any frame.

`W-math.pdl` is converted from `manim/capture.json.gz`, a per-frame Cairo capture of a real Manim CE
0.20.1 scene from the owner's video set; recapturing needs that set and the manim venv (see
`manim/`). Without the capture the build skips `W-math` and keeps the committed file.

All `.pdl` files together are under 40 MB, so they are committed uncompressed.

## Files

| file | what |
|---|---|
| `W-math.pdl` | real Manim CE 0.20.1 scene (amc10-u2c08-functions-graphs, `S05_SplitAtSign`, scene frames 1945-2064): axes, Tex labels, a per-frame readout, the growing graph of abs(x-1), moving dots, a dashed drop line; geometry changes per frame, encoded as visibility groups |
| `W-math-synthetic.pdl` | synthetic Manim-look scene, 120 frames: NumberPlane, vector field, axes, 3 plots, 8 Typst equations + title, shapes; camera zoom/pan, moving/scaling equation, dot on a curve with blurred glow, rotating square, fades |
| `W-illus.pdl` | Kurzgesagt-style scene, 60 frames, 10 057 paths, 50 filtered layers, 2 clipped layers, per-layer parallax groups |
| `F-abut-white.pdl`, `F-abut-color.pdl` | conflation fixture: 97 wedges, 672 mesh triangles, 18 wavy bands, 300 Voronoi cells; shared edges bit-identical; sidecar has per-quadrant union outlines |
| `F-axis.pdl` | axis-aligned rectangles with exact areas (abutting grid with fractional boundaries, thin 0.1-3 unit rects, translucent overlaps); sidecar lists every rect |
| `F-mask.pdl` | one unfiltered layer, rotated/scaled/translated group, star-shaped curved clip, abutting shapes + gradients |
| `F-coverage.pdl` | 360 isolated thin polygons (every 1 degree), 18 circles r = 0.5-200, a Typst text line; nothing within 2 units of anything else |

Fixtures have 4 frames in group 1: identity, translate (0.37, 0.61), rotate 7 degrees about the
canvas centre, scale 1.13 about the centre (F-axis uses axis-aligned scale/translate in frames 2-3).

## Pinned sources and licences

| source | version | licence |
|---|---|---|
| Microsoft Fluent Emoji, "Color" SVGs (90 files listed in `sources/fluent-emoji-files.txt`, SHA-256 in `sources/fluent-emoji.sha256`) | github.com/microsoft/fluentui-emoji commit `1ffb34c752ecf5d402f04cfb4b392c77f57c54bc` | MIT |
| BlankMap-World.svg, Wikimedia Commons | revision 2021-08-14T09:25:37Z, sha1 `45bf62cb455555028cf0a7593ceb7beef08a6298` | Public domain |
| New Computer Modern / New Computer Modern Math (embedded in the Typst CLI) | Typst 0.15.1 (typst-assets 0.15.1) | GUST Font License 1.0; NewCM10-Regular GPL-3.0+ with font exception |
| Real Manim scene (W-math) | Manim CE 0.20.1, owner's video set | owner's own material |
| Procedural geometry (fixtures, sky, hills, stars, aquarium) | this crate | generated |

Rust crates: usvg 0.50.0 (SVG import), kurbo 0.13.1 (stroke expansion, tolerance 0.01 units),
tiny-skia 0.12.0 (preview renderer only; not a reference).
