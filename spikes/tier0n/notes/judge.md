# JD — the judge without bytes (spike/tier0-native, branch `spike/tier0-native-judge`)

The round of 2026-12-11 lifts byte identity with production. A ranked candidate must:
- meet the visual properties: zero bleed, FD15, `b_s` as exact point tests, nonzero and even-odd, the anchor rule;
- be identical to itself on one machine across runs, frame order, thread count and batch size;
- write every pixel every frame.

The judge turns a candidate's final output into figures for each of these. It runs on the host where the candidate
ran, and only figures leave that host. W-math stays on the Mac, mini and L4; it never goes to `palladion-cpu`.
It prints no pixel position unless asked (`--where`).

Code is in `spikes/tier0n/common/`: library `tier0n_judge`, header `include/tier0n/judge.h`, `src/judge.cpp`, tools
`tier0n-judge`, `tier0n-fd15-shim` and `tier0n-judge-cpucost`, and the recipe `tools/judge_bin.sh`.

## What a candidate hands over

`judge::Frame{width, height, rgba8, bs, bs_format}`:
- `rgba8`: tightly packed rows, top to bottom: the final colour over the frame's opaque background, in RGBA8 codes.
- `bs` (optional): four values a pixel in the device's sample order, in one of three forms:
  - `F32`: float;
  - `F16`: IEEE halves, Y5's words 2 and 3;
  - `U8`: unorm8.
- Files on disk use the same bytes: `<prefix>.rgba8` and, for example, `<prefix>.bs.f16`.

Composite rule (H1's): per channel `q(c + (1 - c.a) * bg)`, computed in float32 without contraction, where
`q(x) = floor(clamp(x, 0, 1) * 255 + 0.5)`.

Unwritten pixels: over an opaque background every written pixel's alpha byte is 255. In check runs, a candidate
should clear its target to alpha 0 before each judged frame; `Result::unwritten` then counts the pixels it never
wrote, which is property 3. A target reused across frames without that clear would hide a skipped pixel behind
the previous frame's value.

## The calls

```cpp
#include "tier0n/judge.h"            // link tier0n_judge
namespace jd = tier0n::judge;
palladion::render::tier0::ThreadPool pool(0);
const jd::Frame out{W, H, rgba8, bs, jd::BsFormat::F16};          // bs may be nullptr with BsFormat::None
for (jd::Oracle o : {jd::Oracle::Fxp, jd::Oracle::Production}) {  // FXP: G2's own rule; production: today's frames
  const jd::Reference ref = jd::reference(file, frame, scale, o, pool);  // hybrid64; pass mode for a mask64 candidate
  std::puts(jd::to_json(jd::compare(ref, out)).c_str());
}
std::string h = jd::frame_hash(out);                // identity: BLAKE3 of header, RGBA8, b_s
jd::Bleed b = jd::bleed(fixture_pdl, frame, scale, out);           // F-abut-*: the registered rule
jd::Anchor a = jd::anchor_band(anchor_dir, "V1", out);             // Z-* deep zoom
jd::write_fd15_frame(prefix, frame, "1", out); std::puts(jd::fd15_line("g2", frame, "1", out).c_str());
```

- `compare` returns, for colour and for `b_s` separately:
  - `pixels`, `identical`, `differing`, the share differing, `max_code`, and a histogram `by_code`;
  - `b_s` also gets `max_abs`;
  - `unwritten`.
  - For colour, `identical` means all four bytes are equal.
  - For `b_s`, `identical` means equal in the candidate's own form: F32 bits; F16 against `to_half` of the
    oracle; U8 against `q` of the oracle.
- Oracles:
  - `Oracle::Fxp` is FXP's builder (F = 8, float32 setup) with production's CPU mirror. It is G2's own edge rule,
    so G2's `b_s` should be identical to it and its colour should differ only by its own arithmetic.
  - `Oracle::Production` gives the distance from today's frames. Against it, `b_s` flips 0 and 1 where an edge
    passes within a grid step of a 3D sample position: 8 to 53 pixels a frame in the self-tests below. These
    are point tests on edges that moved, not errors.
- `bleed` applies FD15's rule exactly as `pld-compare` does:
  - it takes the exact union coverage of 1 (from the reference harness's library) and erodes it by 1 px;
  - on those pixels it measures the candidate's shortfall in codes against `to_code` of the exact image;
  - it checks itself against the harness's own `reference::bleed` on every call.
  - It adds `short_px`, the number of interior pixels with any shortfall.
- `anchor_band` takes the Z fixture's band and compares every band pixel with the code of a single coverage of
  the draws' colour.

## The command line (`tier0n-judge`, figures only, one JSON object a line)

- `compare FILE.pdl --cand 'dir/x_f{frame}_s{scale}.rgba8' [--bs '...bs.f16' --bs-format f16] [--frames LIST | --every N] [--scales 1,2] [--oracle fxp,prod] [--mode hybrid64] [--bleed] [--where]`
  prints a line per frame, scale and oracle (with the frame's hash), then a summary per scale and oracle.
- `hash RGBA8 --size WxH [--bs FILE --bs-format F]` prints `frame_hash`.
- `identity FILE...` checks identity hashes:
  - it reads lines `key<TAB>hash[<TAB>label]`, or JSON objects with `"key"` and `"hash"`;
  - it exits 1 if any key has two hashes and names that key.
  - Suggested key: `<workload> f<frame> s<scale>`. The label (run, order, batch, threads) is free.
- `anchor DIR --cand 'dir/Z-{form}.rgba8' [--forms V1,V2]` runs the deep-zoom band on a candidate. Without
  `--cand` it runs on the production and FXP oracles: its self-test.
- `oracle FILE.pdl --frame F --scale S --oracle fxp --out PREFIX` writes the oracle in candidate form
  (`PREFIX.rgba8`, `PREFIX.bs.f32`). It is a stand-in candidate for tests; its files stay on the host.
- `selftest FILE.pdl [--frame F --scale S]`.

## FD15 through `judge_fixtures.py` (the adapter)

The script calls exactly `pld-tier0 render PDL --out PREFIX --frames F --scales S --mode M --threads T`. It then:
- reads the last stdout line as JSON, using `overflows` and `complex_tiles`;
- reads `PREFIX_f<F>_s<S>.f32`: W·H·4 float32, premultiplied RGBA in sRGB-encoded values over the background,
  rows top to bottom (pld-exact's format);
- deletes that file afterwards.

`S` is printed with `%g` ("1", "2"). It also runs `pld-exact` and `pld-compare` from the same `--bin` directory.

There are two ways to plug a candidate in:
- **Its own tool.** The candidate implements that one call. For each frame it calls `write_fd15_frame` (each code
  divided by 255; over an opaque background the composite is opaque) and prints `fd15_line`.
- **The shim, with no candidate code.** Recipe:
  1. Make the bin directory: `spikes/tier0n/common/tools/judge_bin.sh build/release/bin <dir>`. It links
     `pld-exact`, `pld-compare` and `pld-tier0 -> tier0n-fd15-shim`.
  2. Run, inside tools/env from the checkout root:
     `TIER0N_CANDIDATE='<cmd> {pdl} {frame} {scale} {out}' python3 perf/tools/pdl/judge_fixtures.py --bin <dir> --modes hybrid64 --json <out.json>`.
  - The shim runs the command once per frame and scale. The command must write `{out}`, W·H·4 bytes of RGBA8.
  - The placeholders are `{pdl} {frame} {scale} {mode} {threads} {out}`. The command's stdout goes to stderr.
  - Options the script never passes are refused.
  - `TIER0N_SHIM_ORACLE=prod|fxp` renders the judge's oracle instead; that is the adapter's self-test.
  - Pass `--modes hybrid64`: the script judges only that mode, and a candidate with one mode renders it under
    that name.

Self-test, on `palladion-cpu`, frames 0 to 3 at 1080p and 4K, 32 renders each run:

| fixture (1080p / 4K) | production, float (`pld-tier0`) | production through RGBA8 (shim, in process and by command) | FXP through RGBA8 |
|---|---|---|---|
| F-abut-white | bleed 0 / 0; 62.93 / 66.34 dB | bleed 0 / 0; 62.93 / 66.34 dB | bleed 0 / 0; 62.73 / 66.23 dB |
| F-abut-color | 56.91 / 59.92 dB | 56.91 / 59.92 dB | 56.91 / 59.91 dB |
| F-axis | 66.80 / 73.17 dB | 66.79 / 73.16 dB | 66.98 / 70.97 dB |
| F-coverage max / RMS | 0.0787 / 0.0717; 0.0112 / 0.0109 | 0.0795 / 0.0702; 0.0112 / 0.0109 | 0.0724 / 0.0730; 0.0112 / 0.0110 |

- Every judged check passes in all three runs.
- The 8-bit form adds at most half a code, so F-coverage's maximum moves by up to 0.0015 against the float form
  and stays far under 0.12.
- The command path and the in-process path gave identical figures.

## Checks of the judge itself (this Mac unless stated; 84066c100)

- `selftest` on W-math frame 60 at 1080p and F-abut-color frame 2 at 4K:
  - production at 1 thread against production at hardware threads: every colour pixel identical, and `b_s`
    identical in all three forms;
  - the hashes are equal across those thread counts;
  - IEEE half boundaries hold (ties to even, the subnormal edge, 65504 and 65520);
  - a target with every 997th alpha byte cleared counts exactly those pixels as unwritten.
  - FXP against production: 0.17% and 0.14% of pixels differ, by at most 8 and 10 codes; `b_s` flips on 8 and
    53 pixels.
- `compare --bleed` on F-abut-white frames 0 to 3 at 1080p, with FXP's oracle files as the candidate:
  - against the FXP oracle: 0 pixels differ, `b_s` identical;
  - against production: 394 to 5,628 pixels a frame, up to 8 codes;
  - bleed 0 on 5.26 M interior pixels.
- A conflating stand-in (production in analytic mode, frame 2) shows bleed 95 codes on 106,771 interior pixels.
  This agrees with pld-compare's 96 to 98 for analytic over frames 0 to 3.
- `identity` with one key carrying two hashes reports that key and exits 1.
- `anchor` (the Z fixture in `~/.local/share/tier0n/data/`): off pixels in the 50,278-pixel band, from the oracles
  and from candidate files:

  | form | off pixels | largest difference |
  |---|---|---|
  | V0a | 0 | — |
  | V0b (the fixture's failing form) | 3,129 | 124 codes |
  | V1 | 0 | — |
  | V2 | 0 | — |

  The alpha-based `tier0n-anchor-check` counts 3,134 on V0b; the five extra pixels differ by under a code.
  The pass bar is V1 = 0, with V2 reported.

## What lifting identity buys a CPU builder (second priority)

`tier0n-judge-cpucost FILE --every N --scale S --repeat 5` gives core-ms a frame: one thread, arms interleaved
with their order rotating, median over frames of each frame's median. These runs are untimed:
- `palladion-cpu` at a one-minute load of 5 to 21: W-illus-flat and S-60k (cbcc0ab53);
- this Mac at a load of 29 to 52: W-math, which never goes to `palladion-cpu`.

| workload | production | FXP, float32 setup (no binary64) | FXP, binary64 setup | C0+ (production's function) |
|---|---|---|---|---|
| W-illus-flat 1080p | 146.0 ms | 185.4 (1.27x) | 185.1 (1.27x) | 119.6 (0.82x) |
| W-illus-flat 4K | 244.3 | 308.6 (1.26x) | 308.0 (1.26x) | 202.7 (0.83x) |
| S-60k 1080p | 381.8 | 474.1 (1.24x) | 480.4 (1.26x) | 300.2 (0.79x) |
| W-math 1080p (Mac) | 1.73 | 2.16 (1.25x) | 2.15 (1.25x) | 1.58 (0.91x) |
| W-math 4K (Mac) | 2.88 | 3.52 (1.22x) | 3.43 (1.19x) | 2.77 (0.96x) |

At 1 and 8 threads, FXP measured 1.04 to 1.30x production on `palladion-cpu` (`notes/fxp.md`). C0+ measured
1.1 to 2.4x faster than production on the L4 (timed, findings).

Answer: on a CPU, almost nothing.
- **The binary64 that identity pins costs a CPU nothing measurable.** FXP's float32 setup and its binary64 setup
  take the same time, within 1 to 3%.
- **FXP's rule costs a core 19 to 27%.** That is its snap pass plus a 4-wide int64 side test against production's
  8-wide float test.
- **The CPU's gains came from restructuring, which kept identity.** C0+ saves 4 to 21% of a core and 1.1 to 2.4x
  across 28 threads.
- **The other freedoms touch work that is not the bound.** Order-free sums would replace stable orders that C0+
  already gets free from counting sorts, and rule 2 needs a fixed order anyway. A different mask policy changes
  little: S1 found analytic mode barely cheaper. The CPU's floor is the row pass: piece making, ordering and mask
  coverage.
- **Where the freedom pays is the GPU.** It means no binary64 on Metal and none at 1/64 rate on the L4,
  order-free binning, and coverage in the resolve.
- **Recommendation for the CPU.**
  - The offline CPU path keeps production's rule through C0+, the cheaper one.
  - FXP's builder stays as the CPU oracle of GPU output under FXP's rule; that is the judge's `Oracle::Fxp`.
  - A frame rendered by the CPU path and its neighbour rendered by a GPU path differ by the distribution measured
    above: under 2.5% of pixels, at edges, by a few codes.
