# S1 baselines: vello_cpu and Blend2D on PDL v1

Two harnesses render the same `.pdl` display lists (`../common/PDL-FORMAT.md`) so S1 can compare
existing CPU rasterizers, plain and supersampled, with the sparse-strip per-sample-mask prototype.

| Path | What |
|---|---|
| `vello/` | `pdl_vello` (Rust): vello_cpu harness and its own PDL reader (`src/pdl.rs`) |
| `blend2d/` | `pdl_blend2d` (C++): Blend2D harness (reads PDL with `../common/pdl.h`), `build.sh` |
| `common/` | `s1util.{h,cpp}`: code both harnesses link, with a C ABI so they run identical code for it: the exact PDL Gaussian blur and drop shadow, the k x k box downsample, the MSAA-position alpha readout, a persistent thread pool, PNG and `.f32` writers, peak RSS. `harness.h`: C++ CLI, layer extents, JSON |
| `tools/` | `bench.py` (timed sweeps under the measurement lock), `summarize.py`, `eval_fixtures.py` (fixtures against the reference), `abut_quadrants.py`, `make_smoke.py`, `pdl_dump.py` (reader cross-check), `f32cmp.py`, `blur_bench.cpp` |
| `results/<machine>/` | raw timing JSON from `bench.py` |

## Pinned versions

| Component | Pin |
|---|---|
| vello_cpu | crate `=0.4.0` (2026-11-11), features `std, multithreading, u8_pipeline, f32_pipeline`; `Cargo.lock` pins the rest: vello_common 0.4.0, peniko 0.6.1, kurbo 0.13.1, fearless_simd 1.3.0, rayon 1.12.0, cc 1.13.0 |
| Blend2D | git `58ca9460b4138af6e793184682e9324e0a8053b2` (v0.21.3, 2026-09-05), static, Release, JIT on |
| AsmJit | git `6a6cca88d6dccef4c5c1d258b9e12d8699dff842` (2026-09-05, ABI v1_22; Blend2D's CI takes AsmJit HEAD, this is the commit of the Blend2D release day) |
| Rust | 1.97.1 (Mac and L4) |
| C++ | Mac: Apple clang 21.0.0 (Xcode 27.2), `-O3 -mcpu=native`; L4: g++-14 14.3.0, `-O3 -march=native` (s1util only; Blend2D and vello pick SIMD at run time) |

## Build

```sh
# Blend2D harness: clones/pins Blend2D + AsmJit into ~/.local/share/palladion-spikes/s1-baselines/src
# (or the directory given), builds libblend2d.a with CMake >= 3.24 + Ninja, then the harness.
blend2d/build.sh [SRC_DIR]          # Linux: CXX=g++-14 blend2d/build.sh ~/s1/src
# vello harness (build.rs compiles common/s1util.cpp with the cc crate; links zlib)
cd vello && cargo build --release   # Linux: CXX=g++-14 CC=gcc-14 cargo build --release
```

On the L4 the stock CMake (3.22) is too old for Blend2D: `python3 -m pip install --user cmake==3.31.6`
and put `~/.local/bin` first in `PATH`. Rust there is a user-local rustup install (`~/.cargo`).

## CLI (both harnesses)

```
pdl_vello|pdl_blend2d FILE.pdl [--scale S] [--k K] [--frames A:B] [--step N] [--threads N]
                      [--repeat R] [--out DIR] [--prefix NAME] [--json PATH] [--quiet] [--layer NODE]
pdl_vello only:       [--native-filters] [--f32] [--dump]
```

- `S`: 1 = 1080p, 2 = 4K. `K`: supersampling; the frame is rendered at `K*S` and box-downsampled
  `K x K` into float. `--frames A:B --step N`: frames A, A+N, ... < B.
- `--threads`: `-1` (default) all cores; `0` single-threaded (vello `num_threads = 0`, Blend2D
  synchronous context, s1util pool of 1). Multithreaded: Blend2D `thread_count = cores`, vello
  `num_threads = cores - 1` (worker threads besides the recording thread; vello's own default
  caps this at 8), s1util pool = cores.
- `--out DIR`: per frame `NAME_####.f32` (float32 RGBA premultiplied sRGB-encoded, w*h*4,
  row-major, the PDL output format) and `NAME_####.png` (8-bit straight alpha).
- `--layer NODE`: render only that PUSH_LAYER subtree, isolated, onto transparent, and also write
  `NAME_####.b4.f32` (w*h*4 floats): the layer's alpha at the four 4x MSAA positions
  (0.375,0.125) (0.875,0.375) (0.125,0.625) (0.625,0.875), each read from the `K x K` supersample
  containing the position (with `K = 1` that is just the pixel's alpha).
- `--json`: timings. Per frame `[frame, total, raster, filter, downsample]` ms; `total` is from
  the first recorded command to the downsampled float frame (file parsing and path conversion
  are setup, excluded); `filter` is time inside s1util filters; `raster = total - filter -
  downsample` (path rasterization, compositing, and the layer/clip emulation each harness needs);
  medians/percentiles; `peak_rss_mb`. One warm-up frame is rendered first and not timed.
- `pdl_vello --native-filters` (requires `--threads 0`): vello's own blur / drop-shadow filter
  layers instead of s1util (approximate Gaussian, see below). `--f32`: vello's f32 pipeline.
  `--dump`: canonical text dump, `diff <(pdl_vello F --dump) <(tools/pdl_dump.py F)` checks the
  Rust reader against `pdl.py`.
- Environment: `S1_BL_FLATTEN_TOL=<px>` (Blend2D flatten tolerance, default 0.20),
  `S1_BL_PRERENDER=0` / `S1_VELLO_PRERENDER=0` (disable the parallel layer prerender),
  `S1_VELLO_SUB_THREADS=<n>` (vello threads of fallback offscreen contexts), `S1_FILTER_LOG=1`.

## What is native and what is ours

| PDL feature | vello_cpu 0.4.0 | Blend2D 0.21.3 |
|---|---|---|
| Flattening + coverage rasterization, nonzero / even-odd | native (sparse strips, analytic area coverage, flatten tolerance 0.25 px fixed) | native (analytic cell coverage, flatten tolerance 0.20 px default) |
| Solid, linear, two-point radial gradients, pad / reflect / repeat | native, premultiplied sRGB interpolation (peniko default) | native; Blend2D interpolates straight colour into a 256-1024 entry LUT, so where stop alpha changes we insert 31 sub-stops per segment to approximate premultiplied interpolation (ours) |
| Draw opacity | native (colour / stop alpha) | native (`set_fill_alpha`) |
| Isolated layer, layer opacity, clip path | native `push_layer(clip, opacity)` | ours: Blend2D has neither layers nor clip-to-path (only `clip_to_rect`). Offscreen PRGB32 image sized to the layer's device extent; clip path filled into a mask image and applied with native `DST_IN`; opacity via native `blit_image` with global alpha |
| Pass-through layer (no filter, no clip, opacity 1) | drawn into the parent (ours, both) | same |
| Blur, drop shadow | ours (s1util, exact PDL Gaussian) on an offscreen sub-context rendered by vello, composited back as a native image paint (nearest sampling, integer offset: exact copy). vello does have filter layers (`push_filter_layer`: Gaussian blur, drop shadow), but they approximate the Gaussian with a decimation pyramid and panic in multithreaded mode; `--native-filters` measures them single-threaded (about 70 dB from the exact filter on the smoke scene) | ours (s1util), on the offscreen layer image |
| Parallel prerender of filtered layers | ours: the outermost visible filtered layers of a frame are rendered in parallel, one single-threaded vello context per worker, then filtered one by one (each filter multithreaded). vello_cpu's multithreading parallelises within one scene, and 50 small offscreen scenes per frame scaled badly (W-illus 4K raster 177 -> 42 ms on the L4) | same strategy for parity (45 -> 29 ms) |
| Supersampling / MSAA | none in either library (vello's `aliasing_threshold` is a non-AA mode; Blend2D has no MSAA). Ours: render at `k*s`, filters at `k*s` too (blur sigma `sigma*s*k`), box downsample in s1util | same |
| Per-sample coverage at given positions | not exposed by either; supplied only through supersampling (`--layer`, `.b4.f32`) | same |

s1util's Gaussian: separable, radius `ceil(3 sigma)`, weights normalised, transparent outside
the image, float accumulation, 8-bit result; a fractional drop-shadow offset is bilinear
resampling folded into the kernel. Vertical strips run on the pool; all-zero rows are skipped.
Layer extents are conservative (transformed control-point boxes + 1 px, grown by the filter
radius and shadow offset, cut by the clip box and the canvas), so a filter is exact inside the
extent and every byte outside it is transparent.

## Measuring

Every timed run holds the machine's measurement lock (`bench.py --lock`). Example (L4):

```sh
python3 tools/bench.py --machine l4 --lock "flock $HOME/locks/measure" --workloads W-math,W-illus \
    --threads -1 --ks 1,2,4 --step-k4 4 --runs 3
python3 tools/bench.py --machine l4 --lock "flock $HOME/locks/measure" --threads 0 --ks 1,2 --step-st 4 --runs 3
python3 tools/summarize.py results --md
python3 tools/eval_fixtures.py --scales 1,2 --ks 1,2,4    # fixtures vs ~/.local/share/palladion-spikes/s1-ref
```
