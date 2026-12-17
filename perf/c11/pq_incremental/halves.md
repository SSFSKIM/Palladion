# Adjacent overlay half changes: where would equality break?

**Count the entire overlay record.** The captured math play has only
seven single-ULP colour changes at fixed opacity and fixed point
coverage. But the synthetic math animation with fading groups has
44,937 colour changes no larger than one binary16 step per channel
at those same fixed fields, 37,314 of them nonopaque. The flattened
illustration has 99,008 such changes but **all are opaque**. On the
latter, counting splits without opacity would suggest a backdrop
problem where the composite never reads the tone-mapped result.

This is a **between-frame** census, not an estimate of splits
**within** an exposure. No available Y5 shutter sequence in these
inputs. No time interpolation, new capture, package evaluation, GPU
run or 3D content. A pixel transition is one raster coordinate in
two adjacent frames, not a tracked object. Nothing here shows a
screen error or licenses changing the grouping rule.

## What was compared

[Probe](halves.cpp), [results](halves.tsv). The run test in
[composite_common.slang](../../../shaders/frame/composite_common.slang#L153)
compares four raw words when step comparison is enabled. Model that
test with eight halves: premultiplied encoded RGB, mean alpha **a**
and sample alphas **b** in device index order, **not** the entity
ID. Use stock Hybrid64 with the standard pattern and 64×4 groups
over transparent black, without compositing the PDL background.
Resolve each whole list independently on the CPU and apply the
[stock nearest-even conversion](../../../cpp/render/tier0/src/gpu_resolve.cpp#L23)
including subnormals. The unmodified mirror's fragment overflow
policy remains in use.

Simple-cell float colour is **not** guaranteed to match a native
device half for half; the contract allows one code of error.
The two-complex-cell subset uses fixed-point fragment arithmetic
at both ends. Point alphas are specified to match exactly.
A difference small enough to be a single half step can still break
an otherwise constant run; see the independent constructed shutter
case at 53fa0e555. These measurements don't use its light schedule.

All positions at scale 1 (1920×1080), PDL v1 from 5197ba019.
Keep three populations separate:

* **math**: actual captured Manim draw lists, 120 positions. LCS
  encoding switches draw groups on/off. 526 binary group-opacity
  transitions, no intermediate group-opacity change. This does not
  establish object identity across replacement draws.
* **flat**: animated illustration with authored parallax, 60 positions.
  W-illus-flat, not the original layered composition. As in
  [span sharing](spans.md), 5bbf22547's flat_illus.py folds layer
  opacity, replaces gradients with rounded stop means and removes
  filtering, clipping and isolation. Opaque scenery remains in the
  list. No group-opacity changes.
* **fade**: W-math-synthetic, 120 positions, same flattening recipe
  (in particular the two glow blurs are removed). Two group opacity
  tracks change on every transition, including the fading field.
  These are the authored synthetic schedules, **not** an isolated
  fade: camera and object motion also change. Don't attribute each
  switch to a fade. Stock fragment merge counts over the complete
  sequences: 0 math, 162,892 flat, 10,618 fade.

## Census

| Pixel transitions | math | flat | fade |
|---|---:|---:|---:|
| All adjacent pairs × pixels | 246,758,400 | 122,342,400 | 246,758,400 |
| Same eight halves | 246,209,859 | 107,669,152 | 208,611,377 |
| Any difference | 548,541 | 14,673,248 | 38,147,023 |
| RGB changed, a and b fixed | 10,180 | 14,673,248 | 918,326 |
| a changed, b fixed, any RGB | 92,265 | 0 | 8,144,081 |
| b changed, a fixed, any RGB | 41 | 0 | 40,346 |
| Both a and b changed, any RGB | 446,055 | 0 | 29,044,270 |
| Only a changed (same RGB and b) | 0 | 0 | 537,826 |
| Only b changed (same RGB and a) | 39 | 0 | 7,939 |

The four rows after “Any difference” partition it. The last two
are subsets. All 39 math point-only changes include a full 0↔1
sample transition; only 85 of 7,939 do in fade. Across the full
records, **a** changes by one half step in 33 math and 512,255
fade transitions, and by at most 1/255 (nonzero) in 7,466 and
3,662,786 respectively. This doesn't constrain RGB
or b. If all eight differences must be at most 1/255 and at least
one nonzero, the counts are 7,411, 1,120,694 and 3,262,622.

**Fixed a and b only.** A one-ULP change means adjacent nonnegative
half values, not a bitwise XOR of one. Distances in encoded colour
are per-channel maxima after expanding the **stored** halves; no
unpremultiplication, gamma conversion or quantization to 8-bit.

| Changed RGB at fixed a,b | math | flat | fade |
|---|---:|---:|---:|
| One changed component, one half step | 7 | 39,538 | 17,947 |
| Of those, only red | 1 | 11,748 | 10,516 |
| Several components, each one step | 0 | 59,470 | 26,990 |
| Total max one step | 7 | 99,008 | 44,937 |
| Total max 1/255, including one step | 48 | 1,120,694 | 323,995 |
| Of max one step, a < 1 | 7 | 0 | 37,314 |
| Also some b < 1 and complex at both ends | 0 | 0 | 14,545 |

The seven math instances occur in seven distinct frame pairs; each
has a simple cell on at least one side. The other 41 small changes are
opaque. All seven nonopaque changes have b = (1,1,1,1): this does
**not** exclude a backdrop effect. When edge samples are used
[the shader](../../../shaders/frame/composite_3d.slang#L36) falls
back to uniform weights if all four transmissions vanish; where
there is no 3D edge, the backdrop doesn't use b at all. Mean
alpha one is the early return. Even a b-only switch can change
the raw equality test independently of how samples are weighted.
In fade the 17,947 single-component instances include 9,469 in
one transition; their frequency isn't uniform in time.

## Table and checks

Each row: case; changed fields among a,b (fixed, a, b, ab); RGB
class (same, single, several, small **excluding** those two one-step
classes, larger); pixel count; number of adjacent frame pairs
containing it; largest count in a pair; both opaque; both nonopaque
with some point transmission at each end; complex at both ends;
intersection of the preceding two; only red differs among RGB;
nonempty change bounded by one step across all eight fields;
nonempty change bounded by 1/255 across all eight; a changed by one
step; a changed by at most 1/255; any point switched 0↔1.
The all row reports frame count, observations, raw inequalities,
fragment merges, pairs with nonbinary group-opacity changes,
such group changes, and binary group switches.

Self-checks include the adjacent red values 0x2800 and 0x2801,
an additional subnormal, halves on either side of 1/255, point-only
and alpha-only transitions, and both opacity screens. A whole-record
equal/different-only baseline failed the red control. Every population
must sum to the raw inequality count and the full raster denominator.

Reproduce on the assigned Linux CPU, with the two git archives
unpacked under fresh build/captures and build/flatten respectively
as in [spans](spans.md), **also** extracting W-math-synthetic.pdl
from 5197ba019:spikes/s1/data:

```bash
set -e -o pipefail
d=perf/c11/pq_incremental
bash "$d/halves.sh"
p=build/captures/spikes/s1/data
f=build/flatten/spikes/tier0n/tools
flatten() {
  python3 -I -B -c 'import runpy,sys;sys.path.insert(0,sys.argv.pop(1));runpy.run_module("flat_illus",run_name="__main__")' "$f" "$1" "$2"
}
flatten "$p/W-illus.pdl" build/flat.pdl
flatten "$p/W-math-synthetic.pdl" build/fade.pdl
{
  build/halves math "$p/W-math.pdl"
  build/halves flat build/flat.pdl
  build/halves fade build/fade.pdl
} | cmp - "$d/halves.tsv"
```

Flattened fade SHA256
`b0b74d5096928f36e613f68cfe133f2c3fddeeed9209d9fae5224ba781de9923`.
