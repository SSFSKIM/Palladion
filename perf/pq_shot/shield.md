# Can a hidden packet bypass vertical refinement?

The [visibility compiler](atlas.md) recursively splits a connected
group of 2D edges until its order is known throughout a band. If an
already active foreground hides the whole group, computing its
internal order may be wasted work. The risk is confusing three
different statements: previous colour does not matter **here**,
the hidden topology does not matter **later**, and the current
point identifies the same drawing. Only the first follows from
opacity.

## Test and certificates

Use the identical band and packet partition and fixed Q24 arithmetic
as the earlier study. No extra screen-cell occupancy grid. The moment
a packet's conservative x interval is identified, compare its highest
draw ordinal with the already active suffix. Any active drawing above
that maximum cannot change membership inside the packet: a crossing
would have been included. Test three constructions.

* 0. Original ordering, recursive splitting and winding rollback.
* 1. Before sorting the packet's actual crossings or splitting it,
  bypass if an active drawing **strictly above** the maximum has
  individual alpha exactly one in this model. Abort the maximum
  scan as soon as a packet member reaches the current top ordinal.
* 2. In addition, when a nonempty higher suffix has no individual
  opaque paint, composite it twice over black and white. Q24
  source-over with fixed premultiplied sources is channelwise
  monotone including its rounding. Identical final Q24 RGB implies
  a constant map of every valid incoming colour. This is a
  sufficient test, not a condition for a specific scene to agree.
  The additional alpha fold in this arm diagnoses a tempting but
  unsound shortcut.

A bypass emits **no** jump and performs no internal sorting. Transfer
the signed crossing changes of the packet at the band's first y and
record those changes in the existing rollback journal. This is
sufficient by closure and the [packet invariant](atlas.md): net
change is independent of y. A rectangle that begins behind an
opaque foreground but ends beyond it checks the transfer. Simply
deleting its concealed left edge breaks its later reveal. A bypass
also leaves the front ordinal unaffected: at least one higher
positive-opacity drawing remains live across the entire packet.

Compare the complete emitted colour streams, carrier coordinates and
ordinate supports to mode 0; compare a separate stream of **every**
front-ordinal transition, even on equal RGB. This ordinal can be
bound to the current entity (including zero); it is not an 8-bit
colour hash or an ID image. Include positive source opacity even
when it rounds to zero in the Q24 colour model. The point check is
for this numerical model, not a claim of production depth or ID
parity. The small fixtures also run fresh projected masks and verify
pre-round sums. The captures compare compiled representations,
without replaying every camera from the previous study.

## Counterexamples

* A synthetic premultiplied Q24 suffix has two successive opacities
  1−1/8192, first red component 2048 in Q24 units, second red zero.
  Its alpha rounds to one. The first red result over black and white
  is 2048 and 4096 respectively, the second 0 and 1. A further
  half-opacity paint with red 32896 then gives 32896 vs 32897,
  straddling the first 8-bit threshold. The full suffix still has
  unit rounded alpha. This case matters even for a terminal code.
  Setting the first red component to zero instead makes the
  two-layer map constant and tests a legitimate composite bypass.
  These hand-chosen Q24 values are not asserted to arise from a
  particular PDL palette.
* Identical white draws obscure one another. A further paint with
  source alpha 2⁻²⁷ rounds to zero colour opacity but is positive
  for picking. The current entity can change from 17 to 0 to 23
  without a colour transition. Zero is the selected binding, not
  permission to look through to an earlier nonzero entity.
* 64 overlapping translucent rectangles leave a sequence of
  unsuccessful suffix checks: a losing case for proving a cut.

## Verdict

**Use the individual-opaque check on high-overdraw plates. Do not
infer an opaque reset from rounded aggregate alpha.** The stronger
black/white certificate worked on the constructed constant suffix
but paid for millions of tests without finding another bypass on
either capture. Even the cheap check is questionable on sparse math.
Prefer the unmodified packet order when little is hidden.

Private `63167ea3e`, runner `shield`, Linux GCC 11.4, same frozen
f51 pictures as [atlas](atlas.md). Both candidate compilers matched
all original colour intervals with identical carrier endpoints and
all winner transitions. No change to the retained colour payload or
warm projection work; these are **construction counts**, not timings.

| Work | Flat full | Flat opaque | Math full | Math opaque |
|---|---:|---:|---:|---:|
| Candidate visits | 32,395,042 | 24,748,222 | 240,787 | 239,907 |
| Sort comparisons | 67,872,912 | 54,277,600 | 269,415 | 268,727 |
| Recursive splits | 3,524,273 | 2,598,790 | 36,581 | 36,420 |
| Reverse journal updates | 7,750,966 | 5,634,561 | 48,088 | 47,885 |
| Forward updates incl transfers | 7,824,486 | 5,708,693 | 48,982 | 48,781 |
| Paint blends | 16,063,643 | 9,565,678 | 22,614 | 22,242 |
| Packet draw reads added | 0 | 10,514,488 | 0 | 43,893 |
| Active suffix reads added | 0 | 7,049,441 | 0 | 168 |

The 345,586 flat bypasses still require checking 879,302 packet
members for the representative ordinate and applying 678,148
crossings. On math 168 bypasses save just 372 blends. Compound mode
adds 2,594,230 proofs and 6,511,732 extra blends on flat, all
unsuccessful. On the 64 translucent rectangles the 4,096 original
blends remain, plus 4,032 proof blends. A test that merely compared
the number of skipped packets would miss both losses.

There are 1,613,511 front-draw transitions before any coalescing in
flat art, of which 1,317 have no colour jump. On math the counts are
36,375 and 245. These are transitions in the compiled source domain,
**not** the number of final pick mismatches for particular entity
bindings. The diagnostic stores four 32-bit fields per transition
and references the original source edges, including some not in
the colour atlas. This is about 25.82 MB just for the flat winner
records. Don't add that auxiliary table by default. For point-only
queries use a current geometry/strip query or separately priced
winner representation. The peak RSS below is the comparison harness
including two atlases and winner streams.

## Output

The `edges` line belongs to the following `policy` line. `applied`
excludes `transferred`; `blends` excludes `extraBlends`. `notConstant`
counts rounded unit-alpha results whose black and white outputs differ.

```text
case=reveal
edges=8 bandRefs=4 visits=4 packets=4 sort=5 order=0 refine=0 undo=0 leaves=4 applied=4 blends=3 visible=2 merged=0 spans=2 carriers=2 peakLog=4 peakPacketInput=4 bytes=92 capacity=80
policy=0 checked=0 drawReads=0 frontReads=0 opaque=0 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=0 bypassTerms=0 transferred=0 winners=3 sameRgb=1
edges=8 bandRefs=4 visits=4 packets=4 sort=5 order=0 refine=0 undo=0 leaves=3 applied=3 blends=2 visible=2 merged=0 spans=2 carriers=2 peakLog=4 peakPacketInput=4 bytes=92 capacity=80
policy=1 checked=3 drawReads=3 frontReads=1 opaque=1 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=1 bypassTerms=1 transferred=1 winners=3 sameRgb=1
camera=witness fresh=16/1024/32/0/16/4/40 jump=8/512/16/0/8/2/20 suffix=12 blends=12 intervals=20 packedRuns=12 outputB=192
edges=8 bandRefs=4 visits=4 packets=4 sort=5 order=0 refine=0 undo=0 leaves=3 applied=3 blends=2 visible=2 merged=0 spans=2 carriers=2 peakLog=4 peakPacketInput=4 bytes=92 capacity=80
policy=2 checked=3 drawReads=3 frontReads=1 opaque=1 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=1 bypassTerms=1 transferred=1 winners=3 sameRgb=1
camera=witness fresh=16/1024/32/0/16/4/40 jump=8/512/16/0/8/2/20 suffix=12 blends=12 intervals=20 packedRuns=12 outputB=192
case=roundedOnly
edges=16 bandRefs=8 visits=8 packets=4 sort=29 order=4 refine=0 undo=0 leaves=4 applied=8 blends=10 visible=4 merged=0 spans=4 carriers=4 peakLog=8 peakPacketInput=8 bytes=172 capacity=160
policy=0 checked=0 drawReads=0 frontReads=0 opaque=0 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=0 bypassTerms=0 transferred=0 winners=2 sameRgb=0
edges=16 bandRefs=8 visits=8 packets=4 sort=29 order=4 refine=0 undo=0 leaves=4 applied=8 blends=10 visible=4 merged=0 spans=4 carriers=4 peakLog=8 peakPacketInput=8 bytes=172 capacity=160
policy=1 checked=3 drawReads=5 frontReads=7 opaque=0 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=0 bypassTerms=0 transferred=0 winners=2 sameRgb=0
camera=witness fresh=32/2048/64/0/32/8/80 jump=16/1024/32/0/16/4/40 suffix=40 blends=40 intervals=12 packedRuns=12 outputB=192
edges=16 bandRefs=8 visits=8 packets=4 sort=29 order=4 refine=0 undo=0 leaves=4 applied=8 blends=10 visible=4 merged=0 spans=4 carriers=4 peakLog=8 peakPacketInput=8 bytes=172 capacity=160
policy=2 checked=3 drawReads=5 frontReads=7 opaque=0 proofs=2 rounded=2 notConstant=2 endpointPass=0 extraBlends=12 bypass=0 bypassTerms=0 transferred=0 winners=2 sameRgb=0
camera=witness fresh=32/2048/64/0/32/8/80 jump=16/1024/32/0/16/4/40 suffix=40 blends=40 intervals=12 packedRuns=12 outputB=192
case=constantStack
edges=12 bandRefs=6 visits=6 packets=4 sort=16 order=2 refine=0 undo=0 leaves=4 applied=6 blends=7 visible=0 merged=0 spans=0 carriers=0 peakLog=6 peakPacketInput=6 bytes=12 capacity=0
policy=0 checked=0 drawReads=0 frontReads=0 opaque=0 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=0 bypassTerms=0 transferred=0 winners=2 sameRgb=2
edges=12 bandRefs=6 visits=6 packets=4 sort=16 order=2 refine=0 undo=0 leaves=4 applied=6 blends=7 visible=0 merged=0 spans=0 carriers=0 peakLog=6 peakPacketInput=6 bytes=12 capacity=0
policy=1 checked=3 drawReads=4 frontReads=5 opaque=0 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=0 bypassTerms=0 transferred=0 winners=2 sameRgb=2
camera=witness fresh=24/1536/48/0/24/6/60 jump=0/0/0/0/0/0/0 suffix=28 blends=28 intervals=12 packedRuns=4 outputB=192
edges=12 bandRefs=6 visits=6 packets=4 sort=16 order=2 refine=0 undo=0 leaves=2 applied=4 blends=2 visible=0 merged=0 spans=0 carriers=0 peakLog=6 peakPacketInput=6 bytes=12 capacity=0
policy=2 checked=3 drawReads=4 frontReads=5 opaque=0 proofs=2 rounded=2 notConstant=0 endpointPass=2 extraBlends=8 bypass=2 bypassTerms=2 transferred=2 winners=2 sameRgb=2
camera=witness fresh=24/1536/48/0/24/6/60 jump=0/0/0/0/0/0/0 suffix=28 blends=28 intervals=12 packedRuns=4 outputB=192
case=equalRgb
edges=12 bandRefs=6 visits=6 packets=6 sort=17 order=0 refine=0 undo=0 leaves=6 applied=6 blends=6 visible=2 merged=0 spans=2 carriers=2 peakLog=6 peakPacketInput=6 bytes=92 capacity=80
policy=0 checked=0 drawReads=0 frontReads=0 opaque=0 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=0 bypassTerms=0 transferred=0 winners=6 sameRgb=4
edges=12 bandRefs=6 visits=6 packets=6 sort=17 order=0 refine=0 undo=0 leaves=6 applied=6 blends=6 visible=2 merged=0 spans=2 carriers=2 peakLog=6 peakPacketInput=6 bytes=92 capacity=80
policy=1 checked=5 drawReads=5 frontReads=0 opaque=0 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=0 bypassTerms=0 transferred=0 winners=6 sameRgb=4
camera=witness fresh=24/1536/48/0/24/6/60 jump=8/512/16/0/8/2/20 suffix=24 blends=24 intervals=20 packedRuns=4 outputB=192
currentIds=17/0/23
edges=12 bandRefs=6 visits=6 packets=6 sort=17 order=0 refine=0 undo=0 leaves=6 applied=6 blends=6 visible=2 merged=0 spans=2 carriers=2 peakLog=6 peakPacketInput=6 bytes=92 capacity=80
policy=2 checked=5 drawReads=5 frontReads=0 opaque=0 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=0 bypassTerms=0 transferred=0 winners=6 sameRgb=4
camera=witness fresh=24/1536/48/0/24/6/60 jump=8/512/16/0/8/2/20 suffix=24 blends=24 intervals=20 packedRuns=4 outputB=192
currentIds=17/0/23
case=transparent
edges=256 bandRefs=128 visits=128 packets=128 sort=1030 order=0 refine=0 undo=0 leaves=128 applied=128 blends=4096 visible=128 merged=0 spans=128 carriers=128 peakLog=128 peakPacketInput=128 bytes=5132 capacity=5120
policy=0 checked=0 drawReads=0 frontReads=0 opaque=0 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=0 bypassTerms=0 transferred=0 winners=65 sameRgb=0
edges=256 bandRefs=128 visits=128 packets=128 sort=1030 order=0 refine=0 undo=0 leaves=128 applied=128 blends=4096 visible=128 merged=0 spans=128 carriers=128 peakLog=128 peakPacketInput=128 bytes=5132 capacity=5120
policy=1 checked=127 drawReads=127 frontReads=2079 opaque=0 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=0 bypassTerms=0 transferred=0 winners=65 sameRgb=0
edges=256 bandRefs=128 visits=128 packets=128 sort=1030 order=0 refine=0 undo=0 leaves=128 applied=128 blends=4096 visible=128 merged=0 spans=128 carriers=128 peakLog=128 peakPacketInput=128 bytes=5132 capacity=5120
policy=2 checked=127 drawReads=127 frontReads=2079 opaque=0 proofs=63 rounded=0 notConstant=0 endpointPass=0 extraBlends=4032 bypass=0 bypassTerms=0 transferred=0 winners=65 sameRgb=0
case=math
edges=6003 bandRefs=6895 visits=240787 packets=75702 sort=269415 order=9333 refine=36581 undo=48088 leaves=39121 applied=48982 blends=22614 visible=36130 merged=31552 spans=4578 carriers=4546 peakLog=56 peakPacketInput=565 bytes=182620 capacity=327680
policy=0 checked=0 drawReads=0 frontReads=0 opaque=0 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=0 bypassTerms=0 transferred=0 winners=36375 sameRgb=245
edges=6003 bandRefs=6895 visits=239907 packets=75359 sort=268727 order=9300 refine=36420 undo=47885 leaves=38771 applied=48608 blends=22242 visible=36130 merged=31552 spans=4578 carriers=4546 peakLog=56 peakPacketInput=565 bytes=182620 capacity=327680
policy=1 checked=39907 drawReads=43893 frontReads=168 opaque=168 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=168 bypassTerms=197 transferred=173 winners=36375 sameRgb=245
edges=6003 bandRefs=6895 visits=239907 packets=75359 sort=268727 order=9300 refine=36420 undo=47885 leaves=38771 applied=48608 blends=22242 visible=36130 merged=31552 spans=4578 carriers=4546 peakLog=56 peakPacketInput=565 bytes=182620 capacity=327680
policy=2 checked=39907 drawReads=43893 frontReads=168 opaque=168 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=168 bypassTerms=197 transferred=173 winners=36375 sameRgb=245
case=flat
edges=683083 bandRefs=746756 visits=32395042 packets=8508665 sort=67872912 order=3247980 refine=3524273 undo=7750966 leaves=4984392 applied=7824486 blends=16063643 visible=3147899 merged=2773298 spans=374601 carriers=339419 peakLog=1580 peakPacketInput=14886 bytes=14421140 capacity=20971520
policy=0 checked=0 drawReads=0 frontReads=0 opaque=0 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=0 bypassTerms=0 transferred=0 winners=1613511 sameRgb=1317
edges=683083 bandRefs=746756 visits=24748222 packets=6399858 sort=54277600 order=1887825 refine=2598790 undo=5634561 leaves=3455482 applied=5030545 blends=9565678 visible=3147899 merged=2773298 spans=374601 carriers=339419 peakLog=1572 peakPacketInput=14886 bytes=14421140 capacity=20971520
policy=1 checked=6362865 drawReads=10514488 frontReads=7049441 opaque=345586 proofs=0 rounded=0 notConstant=0 endpointPass=0 extraBlends=0 bypass=345586 bypassTerms=879302 transferred=678148 winners=1613511 sameRgb=1317
edges=683083 bandRefs=746756 visits=24748222 packets=6399858 sort=54277600 order=1887825 refine=2598790 undo=5634561 leaves=3455482 applied=5030545 blends=9565678 visible=3147899 merged=2773298 spans=374601 carriers=339419 peakLog=1572 peakPacketInput=14886 bytes=14421140 capacity=20971520
policy=2 checked=6362865 drawReads=10514488 frontReads=7049441 opaque=345586 proofs=2594230 rounded=0 notConstant=0 endpointPass=0 extraBlends=6511732 bypass=345586 bypassTerms=879302 transferred=678148 winners=1613511 sameRgb=1317
peakKiB=185856
```
