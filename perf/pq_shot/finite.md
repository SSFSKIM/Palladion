# A common permutation survives even the overflow path

**Do not build a general shot cache of canonical command lists for parallax.**
Use the algebra to separate a common exact case from the rare pixels where an
uncapped resolve changes the result. The full shot placement, random requests and
output controls are in [the first study](README.md); this isolates the part that
its unlimited terminal histogram cannot prove for the current fragment rule.

Private `9950e67a8`, [finite.cpp](finite.cpp), same reproduction as the first
study with argument `finite` after `probe.sh`. GCC 11.4, one unused-function
warning (the other model's direct colour oracle). Untimed numerical model.
Transparent base, all active commands treated as MASK including full coverage.
This deliberately isolates the six-slot logic: **not** Hybrid64 selection, Y5
rounding, actual strips, C12 or a GPU result. Same geometry, two palettes as
before. The result compared is Q24 premultiplied RGBA **before** half packing,
plus overflow count. No substitution in either existing key domain.

## Identity

For each command, refine every current class of sample lanes in deterministic
order, uncovered before covered. Allocate contiguous ranges of the same
populations in the new label space. By construction their parent retained all
previous decisions: this defines one common relabelling for all 64-bit masks of
the pixel. Preserve four named coverage bits per command separately: reading
them off the relabelled mask would change the bit vector at 629,479 and
1,506,816 command visits on the two workloads, not necessarily as many
resulting point alphas. Neither point alpha nor ID output is exercised here.
See [the induction](README.md#could-a-related-quotient-preserve-the-actual-resolve).

At every interval evaluate the original mask commands in original order; compare
to the cached representative under both palettes. Recompute all colour-dependent
choices after edits. Both checks passed; the two palettes made the same set of
pixels overflow in this sample but the **number of merges changed**. A separate
seven-singleton witness overflows on distinct opaque colours and not when they
are equal. No reuse of a previous overflow decision.

**Sufficient no-merge certificate.** If there are at most six distinct joint
membership patterns, no palette can force a seventh slot. Each live fragment
is a nonempty union of those classes. A translucent split needs one additional
slot only when it leaves both sides nonempty. An opaque insertion can need
another slot only when all six remain nonempty outside the inserted mask. Either
case would imply at least seven classes. Thus the mean of the independently
composited classes is exact up to the *same* final Q24 rounding for all certified
pixels. The probe checks this against the finite model, using two palettes and
no prefix removal. Seven classes do not imply a merge: W-math has one such pixel
and no overflow. This test is a sufficient proof, not an efficient selector yet.

## Cost and error

W-math 0–119: 19,469 raw lists become 5,943 canonical lists (11,730 commands),
compared with 151,328 canonical lists interned afresh per frame. Its 2,990 safe
terminal signatures include a stack identifier for each named point in addition
to the weighted histogram; do not compare their count directly to the 1,004
colour-only signatures of the first study.

W-illus-flat 0,5,11: 678,619 raw lists become 613,843, still 10,091,402 commands.
At 12 bytes per command (u64 mask, u32 style plus named bits) and 4 per start,
that is **123,552,196 bytes** even before placement, vs 24,883,200 packed
picture bytes. This layout is not a lower bound: it includes hidden prefixes
for the merge-count comparison and duplicates common subexpressions. The
certificate shrinks the unresolved set to 21,012 programs / 220,294 commands
but requires 27.50M class visits and 25.57M stack probes to form the safe
tables here. Compare reacting directly to the original overflow branch before
paying for such a certificate.

Of the 6,220,800 parallax pixels, 21,139 are uncertified, 4,144 overflow
and just 348 (edited: 299) differ by more than 1/255 in any premultiplied
channel from the independent unlimited-stack mean. The worst errors are
845,323 and 933,962 units of 2^-24, about 12.85 and 14.20 codes respectively.
These are not finished frame deltas, perceived differences, or error against
continuous area. Full prefix masking and weighted means can conceal an overflow.
The probe does not justify a production change. The quantitative question is
whether one can avoid the merge error at lower cost than a separate pass.

```
math frames=120 px=248832000 intervals=1735777 crossings=54249806 rawLocal=335930 permLocal=151328 raw=19469 perm=5943 rawCommands=26888 permCommands=11730 partVisits=1663520 stackTries=1522031 stacks=5 labelledBitMutations=629479
riskPx=1 riskRuns=1 riskIds=1 riskCommands=7 safeExpressions=2990 safeTerms=6499 overflowingExpressionsEitherPalette=0 switchedPx=0
overflowPx=0 merges=0 nonzeroPx=0 aboveOnePx=0 maxErrorQ24=0
overflowPx=0 merges=0 nonzeroPx=0 aboveOnePx=0 maxErrorQ24=0
processHighKiB=12060
parallax frames=3 px=6220800 intervals=1270594 crossings=111030164 rawLocal=790433 permLocal=738444 raw=678619 perm=613843 rawCommands=10672430 permCommands=10091402 partVisits=27501618 stackTries=25567275 stacks=2654 labelledBitMutations=1506816
riskPx=21139 riskRuns=21093 riskIds=21012 riskCommands=220294 safeExpressions=204672 safeTerms=552487 overflowingExpressionsEitherPalette=4141 switchedPx=0
overflowPx=4144 merges=8278 nonzeroPx=1471 aboveOnePx=348 maxErrorQ24=845323
overflowPx=4144 merges=8313 nonzeroPx=1417 aboveOnePx=299 maxErrorQ24=933962
processHighKiB=538092
```
