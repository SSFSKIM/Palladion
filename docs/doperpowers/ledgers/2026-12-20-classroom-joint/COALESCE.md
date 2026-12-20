# When to combine preview edits

The endpoint matters. If the editor has displayed A and **must**
show B before C, compare each patch against the current resident and
publish each result, as [compact replay](COMPACT.md) does. When B
has been superseded before publication, the source side can combine
two patches without inspecting any donor or rendering either edit.
This changes what is published, not how the final shutter is evaluated.

## Composition

Every submitted BPR1 block is an independent replacement of one
**entire exposure** at one address. It includes explicit erasures.
Predictors reset at the exposure boundary. After the producer has
verified A→B→C with the same world, grid, timeline and estimator,
[coalesce.cpp](coalesce.cpp) takes the sorted union of addresses.
For each of the two exposure bits separately, copy the later payload
when present, otherwise the earlier payload. Emit one new gap and
presence mask. The cursor validates each block with the actual receiver,
including those later overwritten, but retains only its byte span.
No decoded address table, light, shutter history or source comparison
is needed. Both input byte arrays and an output reserved to their
total length are live; the bound on the output holds because none of
the surviving address gaps can increase.

The resulting patch targets A, **not** B. The ordinary receiver
compares the result with A, so exact returns to A require no rendering.
The outer binding is still required: BPR1 has no self-contained parent
identity, and the folded file in this test never leaves the invocation.
Only after writing the folded packet does the audit load A. It checks
both sequential replay and direct application of the folded bytes
against the full C source, all ordered records and exact direct masks.
This is a source comparison, not another measured C render.

## Why not just take the latest update?

| Fixed sites | Dispersed | Contiguous |
|---|---:|---:|
| [Input](compact.counts) A→B + B→C, bytes | 100,161 | 1,800,849 |
| Parsed blocks / overwritten blocks | 4,236 / 2,052 | 64,800 / 32,400 |
| Earlier-only blocks retained | 132 | 0 |
| Folded A→C bytes | 52,090 | 886,938 |
| Changed exposures A→B + B→C | 1,413 + 1,145 | 25,027 + 20,995 |
| A→C changed exposures | 1,143 | 20,765 |
| Exposures changed twice and exactly restored | 334 | 5,726 |
| Stale records using only B→C on A | 268 | 0 |
| Wrong opening labels using only B→C on A | 20 | 0 |

The [window](window.counts) is a real reversal of the transport
decision. Both patches replace **every exposure** in the crop, so the
fold output equals the last packet and no history is needed there.
That special case does not extend to the dispersed grid, where 43
exposures become stale if the first patch is lost. Both results cover
16,200 addresses, not an entire image. Neither ratio is a timing.

The site-level last-writer mutant at `67557703e` failed with
`lost an earlier exposure or failed to erase`; exposure selection passed
the same test and the byte-level associativity, erasure, sign-bit,
idempotence, empty, repeated-fan and truncated-input controls.
Reproduction: same private CPU staging as compact, reverify the ordered
manifest and run `coalesce PATCH1 PATCH2 NEW_OUTPUT COLD FRESH2`.
The verified exports were generated at `4c23cfa60` (dispersed) and
`73b013cd6` (window). Tests do not count a projection of the old
frame into the revised frame as a hit.
