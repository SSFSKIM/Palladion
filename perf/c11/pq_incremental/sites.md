# Which allocation sites remain?

Diagnostic second link after **both** [Path32 interventions](narrow.md),
same M4 engine pin, default Worker, packages and commands. Aggregate
[by stack family](sites.tsv); costs exclude the first frame. Do not
reset all of this storage at a frame boundary.

| Shot, steps | Released during describe | By release of returned frame | No release seen yet |
|---|---:|---:|---:|
| morph 1 | 41.36 / 13,063 | 10.00 / 1,530 | 36.95 / 8,495 |
| morph 8 | 258.81 / 112,638 | 23.82 / 5,131 | 290.28 / 66,121 |
| vertex 1 | 30.90 / 24,051 | 10.00 / 1,196 | 22.92 / 7,285 |
| vertex 8 | 207.88 / 206,517 | 36.07 / 5,871 | 182.54 / 56,653 |

Calls / requested bytes per later frame, **disjoint** columns. This is
a lifetime screen, not a bound on peak live allocation. Attribute each
ordinary new request by the stack when issued. For that frame's new
requests only, match ordinary sized and unsized deletes through exit
and release. The last bucket includes block, path and memo ownership
needed beyond the call and any delete not visible at this static link;
it does not imply a leak or that every object lasts the whole job.
A consumer can retain the returned frame arbitrarily long; its pins are
not request-local scratch. A vector growth can have both temporary
and escaping allocations at the same call site.

### Where to look, in decreasing confidence

* At 8 steps on morph, **42,336,256** of the 60,035,832 bytes released
  during describe are still the 16 KiB Encoder spill: 2,321 leaf-group
  hashes and 263 sections digests. On vertex 8 the analogous count
  is 2,208 + 485 = 44,122,112 bytes. These **exclude** Path32. A single
  Encoder improvement addresses all three. Preserve the optional
  preimage tap and measure the SIMD trade-off for long sequences of
  leaf hashes, not just contiguous arrays.
* At 595c88aaa, writer.cpp:1781,2108 constructs a local Leaf4Hasher
  before choosing it or ctx_.leaves. worker.cpp:614 supplies the latter.
  leaf4.cpp:115 resizes scratch even on this unused local, 1,088 bytes
  each. At 8 steps 2,575 such allocations on morph, 3,916 on vertex.
* cpp/eval/src/expr_program.cpp:368, Program::evaluate calls the
  Run<ValueD> constructor at line 171 (main, plus loop state if
  applicable). On morph 8, 35,520 allocations / 7,394,304 bytes,
  all returned during describe; on vertex 8, 19,458 / 55,869,240.
  All 35,520 on morph 8 are from clip_value; vertex 8 has 8,176
  from clip_value, 7,918 from realize_expr_path and 3,364 from
  SceneEvaluator::Impl::base_value (resolved Point/span<double> overload).
  An explicit bounded scratch lease must preserve independence of
  recursive or concurrent evaluations and price its high-water size.
* Writer::overlay_step_exact, writer.cpp:1853 onward: list, pieces,
  blocks, written ranges, mover inserts and group recomputation.
  On morph 8 group scratch costs 20,701 calls but only 475,797
  bytes. The final list and pins can belong to a frame. The 35,916
  Path32, 33,840 morph_at and 47,920 geometry/narrow memo allocations
  on morph 8 all had **no** observed release at the end of the frame.
  A scratch allocator is not a substitute for that ownership.

### Attribution limits and replay

[sites.h](sites.h) uses fixed diagnostic arrays (16,384 requests per
frame, 4,096 stacks, 11 return addresses, one thread). Abort on exhaustion,
unmatched address reuse or missing charges. No sampling or timings.
The initial diagnostic mistakenly attempted to register the independent
reference calls after the measured describe; its phase assertion fired.
Registration now ends at describe exit; deletion tracking continues
through release. [sites.py](sites.py) resolves the executable's addresses
with addr2line, including inline frames. The writer line map subtracts
three lines inserted by price.cmake. This categorization is pin- and
compiler-specific; unrecognized sites stay in the totals. External allocator internals are not inferred. Require every original
key, every count and every requested byte to match the separate fused
replay with the profiler disabled.

Follow [narrow.md](narrow.md) including its original logs. Stage
sites.h, sites.py, sites.tsv as well before configuring the private
CMake hook. Linux release, Clang with DWARF4 line tables for the
private translation unit, binutils addr2line. Build pq-sites only in
addition to pq-price; under the same load limits:

```bash
set -e -o pipefail
for n in morph_algebra vertex_form; do
  for k in 1 8; do
    build/release/bin/pq-sites "$r/src-$n/scene.pldn" "$k" fused > "$r/sites-$n-$k.log"
  done
done
python3 -I -B "$p/sites.py" build | cmp - "$p/sites.tsv"
```
