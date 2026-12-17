# A finite proxy changes the 4K decision

**Use the whole expanded card box, not individual glyph masks.**
With the [floor certificate](README.md), even charging the entire
box against the floor crosses all three reachable scratch thresholds
on f17, f51 and f83. For **both products recycled**, a still simpler
full-width strip between the card and the progress bar suffices.
A full-width strip does not recover the stored-view gains in general.

This is a calculation from two separate CPU studies, not an execution
of the proposed layout. The TraceCharge author supplied the observations
below from df003801a, `cpp/render/frame/tests/shutter_trace.h:16–76`
and `DISABLED_TraceCharge`. The [original coverage probe](observed.txt)
at dff8e16d0 treated the display plane as infinite. The tighter result
still depends on that probe's floor coverage model, including winding,
projection and raster assumptions. Neither trace proves native coverage,
device admission or speed. No further host run here.

## Substitute the proxy for the infinite plane

At 3840×2160, no mesh is display-referred. For each of five display
glyphs × eight poses the sizing test uses the **padded** PreparedView
box and original draw MVP. It expands the four affine corner transforms
for float error, uses `regions::project` (positive w, dot-product and
snap guards, `cpp/render/regions/src/regions.cpp:10–59`) and expands
outward another entire tile per side. Positive homogeneous w makes
the projected triangle lie inside the projected vertex bounds. A
failed guard or missing provenance must fall back, not drop a draw.
Here one box encloses all 40 proxies. Coordinates are half-open 8×8
tile indices, not pixels.

| Frame | Min nominal w | x × y | Box tiles | Individual union |
|---|---:|---|---:|---:|
| 17 | 5.12371 | [191,229) × [138,157) | 722 | 614 |
| 51 | 5.86174 | [332,366) × [160,177) | 578 | 499 |
| 83 | 7.60689 | [353,379) × [109,123) | 364 | 320 |

No box touches the three general rows [260,263). Remove those 1,440
tiles from the measured all-pose floor: they all belonged even to
the stricter infinite-plane certificate (difference between `allPoses`
and `trimBar`). Then charge the **entire** box, including any area
outside the floor. This is a lower bound on safe tiles, not a measured
intersection. Each retained tile removes 1,024 B from the 268,369,920 B
mixed history. U8 state traffic is seven writes and seven reads.

| Frame | Floor after bar | Safe ≥ | History B ≤ | State traffic B ≤ |
|---|---:|---:|---:|---:|
| 17 | 63,308 | 62,586 | 204,281,856 | 2,859,945,984 |
| 51 | 63,769 | 63,191 | 203,662,336 | 2,851,272,704 |
| 83 | 63,901 | 63,537 | 203,308,032 | 2,846,312,448 |

The actual mixed scratch requests and charges supplied for f51 and
f83 equal the f17 inputs in the [placement table](README.md#work-and-placement).
Holding the placement fixed, the additional class changes on **both**
trace classes are:

| Screen planes | Views | MiB mixed → with box | Most tiles needed for that drop |
|---|---|---:|---:|
| 8 | stored | 1,920 → 1,792 | 47,722 |
| 8 | recycled | 1,664 → 1,664 | 83,066 for any drop |
| 1 | stored | 960 → 896 | 58,026 |
| 1 | recycled | 768 → 704 | 27,834 |

These are exact class outcomes for the modeled substitution: even the
pre-box counts cannot reach the next threshold (another 65,536 tiles
for a 64 MiB step or 131,072 for 128 MiB). Switching to individual
unions improves the pessimistic tile bill by only 108 / 79 / 44.
This result supersedes the infinite-plane **placement recommendation**
for these three cases, not the need for a valid visibility proof.

## Addressing cost

One floor interval minus one rectangle leaves at most two intervals
per tile row. For example, store a row-major offset in 16 B units
(25 bits suffice even for 64 B × 8,294,400), four 9-bit tile
endpoints in [0,480] and a general-row bit. This fits two u32 words.
The CPU computes prefixes over 270 rows. In a nongeneral row, subtract
the count of earlier certified pixels from twice the ordinary linear
index within that strip, adding the strip base. Count previous full
scanlines of the strip as well as the current partial scanline.
General rows use four units per pixel. Keep global coordinates on cuts.

At df003801a the existing mixed-row stream entry is one u32. Replace
it, not the 128-byte push block. The new directory is 2,160 B →
2,304 B aligned instead of 256 B: **+2,048 B of Stream**, not Scratch.
Measured Stream requests 6,156,544 / 6,160,640 / 6,164,736 B therefore
stay below 6,291,456 B, in the same 6 MiB class. No texture or
readback change is assumed. A full frame of eight steps has 1,036,800
8×8 groups before cut duplication. One 8 B read per group instead
of 4 B adds 4,147,200 logical bytes; independent per-pixel fetches
would add 265,420,800 B. Neither is device traffic. Charge also 160
corner transforms, 40 guarded bounds, integer decoding, extra branches
and any synchronization. This replaces the plane test, not the floor
test or the proof of constant overlay outside the bar.

## How much simpler can the geometry get?

There are two different row shortcuts.

1. **Keep the floor intervals, exclude the card's full-width rows.**
   Subtracting 19, 17 or 14 rows of 480 tiles leaves at least 54,188 /
   55,609 / 57,181. This always reaches the eight-screen stored and
   one-screen recycled targets. For f83 the first two rows end at y=888,
   above any floor (below), so at least **58,141** remain. For f17 and
   f51 at least 6,004 and 6,528 floor tiles respectively are actually
   in those rows, leaving at most **57,304 and 57,241**: neither reaches
   even Apple's 57,423 one-screen stored threshold. A single interval
   still wants a strip base and endpoints. It saves little metadata.
2. **Require a full-width floor strip as well.** [1600,2080) is below
   all three boxes and above the bar. This gives 60 × 480 = **28,800**
   tiles, enough for both one-screen recycled cases. History is
   238,878,720 B. Two packed intervals (bar and strip) fit 8 B in
   the original 256 B aligned stream reservation. No full-width floor
   strip above y=1200 is safe all the way across. Even taking every
   full row from 1200 down except the bar gives at most 56,160 tiles,
   insufficient for one-screen stored on either class.

**A single tapered region suffices for all the box results.** On these
poses use the inner polygon x=1920±640 at y=1040, widening linearly to
the full width at y=1376, then full width to the bottom. Clip out the
bar and card box. For its first 42 tile rows k=0..41, round inward at
each row's top: width 160 + 2 floor(160k/42). Sum 13,240 tiles
(the floor sum is 3,260). Add 95 full rows outside the bar: 58,840
tiles. Even minus 722 leaves **58,118**, just 92 tiles beyond the
hardest reachable threshold. This orientation-independent inner
control avoids fitting each side at each pose but still needs a
verified floor and the proxy checks. The measured clipped floor has
much more margin; prefer that if it is already available.

## Geometry behind the row bounds

Analytic check for this pinhole orbit and grid only. In the horizontal
basis of camera radial and tangent vectors, write a point on Z=0 as
(r,l). At pixel edge coordinates (x,y), put F=1080/tan(20°),
t=(y−1080)/F and u=(x−1920)/F. From the 7.5 m orbit, 3.2 m eye and
1.2 m target in `perf/tools/w3d/src/w3d.cpp:92–99`,

    r = (62.65 t − 9) / (2 + 7.5 t)
    l = 3.2 sqrt(60.25) u / (2 + 7.5 t)

The disk r²+l² < 36 fits inside the floor for every azimuth. With
positive w, inside tests at vertices suffice for straight-sided
regions. For the tapered polygon, even expanding each tested vertex
by ±2 px in x,y, the corner radii at y=1040, 1376 and 2160 are below
5.98, 5.98 and 4.6 m respectively (2967 < F < 2968). This includes
the simpler lower strip. For y≤888 the inverse radius already exceeds
the square's 6√2 m maximum at the centreline, or the ray cannot hit
the ground in front. At y=1200 the edge |l| exceeds 6.95 m and grows
upward until the horizon. One of |sin azimuth|, |cos azimuth| is
above .87 at each of these poses. The two opposite edges then span
more than 12 m along at least one world axis.

For f17, azimuth 60.5° through 61.15625°, use sin < .877 and
cos < .493. On y=[1104,1168] the centred 272 columns of tiles fit;
on [1168,1256] take offsets [−1536,+1248] px (348 columns).
Including ±2 px, the first has |r|<4.16, |l|<4.45; the second
has −3.26<r<0, −5.82<l<4.74. In world coordinates
(r cos−l sin, r sin+l cos) both rectangles are strictly inside
[−6,6]². This gives 8×272+11×348 = 6,004. For f51 the central
384 tile columns through [1280,1416] have radius below 5.6 m
including the same padding, hence 17×384 = 6,528.

These generous margins are for the CPU model. To relate them to
the snapped grid, a sufficient bound is 0.001 per homogeneous x,y,w
component relative to the analytic camera, including snap. On the
pinned ground |x_world|,|y_world|≤6, relative translation ≤7.5 per
axis, unit view rows and projection scales <3. Float narrowing and
separate float products and sums fit this allowance (even 64 unit
roundoffs on magnitude 100 give <0.0004; a half subpixel at w<17
adds <0.00004 in clip units). The two screen equations then have
residual below .0021 each for these viewport tests. Inverting them
with 2+7.5t > 1.46 for y≥870 perturbs r and l by less than .005 m
each. This also bounds motion of a straight projected boundary segment
by interpolating the homogeneous endpoint residuals. The ±2 px test
allows for the probe's half-pixel inset. The argument assumes the
same intact grid, clipping domain and fixed four-sample model as the
[original proof](README.md); it is not an error guarantee for native
rasterization. A changed camera, floor, display source or unsupported
projection needs a new certificate or the mixed fallback.
