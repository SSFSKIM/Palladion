# Colour at eight midpoints, selection at opening

The [moving-glint sweep](TIME-QUALITY.md) found a large phase effect
at equal display sample count. Its dense packet could not say what
eight real colour samples and a distinct opening query cost. This
private comparison treats the opening **selection** as an output,
not an extra shutter sample or a full hidden four-lane buffer.

[Driver](eight-quality.cpp): `d55910437` on `d40229f46` plus the
separate eight-packet reader. Same fixed lift-105 panel, converted
Japanese Classroom by NovaZeeke via Benedikt Bitterli (CC BY 3.0,
keep the staged conversion and licence), same AgX notice. Strict
C++20, `eight-quality MID LEFT < room.txt`. No dense clock input.

* The first display sample in MID is 735,000 Flicks after opening;
  the sensor has already moved .375 px. LEFT samples the opening.
  Both resolve eight actual display records using fresh visibility,
  boundary conditioning and maximal stock runs. The opening label
  cannot create a run break. Compare MID minus LEFT on finished
  codes, rounded bytes, display luminance and signed frame changes.
  This reports a difference between schedules, not an accuracy score.
* Each arm pays for one label lookup per site and frame. A nonzero
  label selects Screen. Otherwise pay the nearest lane-zero ray
  (.375,.125) at the actual opening, independent of displayed alpha.
  Keep the tagged face+1 (zero for sky). No inherited hits or shared
  solver between arms. The opening bill excludes the separate
  producer's cost of discovering the labels.
* MID seals and releases its reader before LEFT opens. Only after
  both seals, check both selections against LEFT's first display
  owner and an independent full four-lane rebuild, including every
  queried depth bit. Substituting the first midpoint for Screen,
  camera or both can expose different mistakes; the counts
  need not add. A changed depth at unchanged selected ID is reported
  separately, not counted as a changed pick. A wrong opening tick
  is invalid even if its pick happens to agree.
* Reverse reduction, saved label and depth traces, full lane rebuild
  and wrong-time solves are verification only. Output and audit
  payload sizes are not process peaks. A post-hoc comparison with a
  denser clock belongs outside the playback path.

## Result: keep a separate opening query

Source `a79df43cf`, receipt `78ed0847e:docs/doperpowers/ledgers/2026-12-20-classroom-joint/eight.counts`.
Both arms selected the same 1,423 Screen and 1,457 underlying
hits, with **zero** tag, ID or queried depth mismatches. Each paid
1,457 rays, 556,371 box visits and 223,168 triangle tests, matching
the independent opening study's ordinary nearest-ray bill.

Using first-midpoint Screen instead got 47 picks wrong (20 lost
Screen, 2 gained it, 25 changed Screen ID). Moving just the 3D
query got 100 picks wrong; even the other 1,357 underlying hits
changed depth bits. Substituting both got 147 wrong. Colour
sampling and selection must carry separate times and identities.

| Arm | Visible steps | Conditioned | Base shades | Base views | Wire B |
|---|---:|---:|---:|---:|---:|
| MID | 14,016 | 1,329 | 16,647 | 3,081 | 102,465 |
| LEFT | 13,765 | 1,327 | 16,564 | 3,057 | 102,894 |

MID's 261 opening bytes fit inside the reduction in display bytes.
They still cost two opening snapshots and 4,434 draw expansions,
even though only five draws reached flattening. Neither arm paid
for a ninth area solve. After publication, all 23,040 records and
2,880 opening labels per arm matched the dense packet. The nine
endpoint, jump and spatial score rows reproduce the sweep with
signs reversed (jump RMS 11.854 codes, 1,199 changed byte jumps).

This establishes eight-only playback on this panel. It does not
establish a production default: the [sweep](TIME-QUALITY.md) used
one translating sensor and two frames. Neither opening selected sky.
An independent action and coverage domain should test the same
timing split without assuming translation reuse or similar opacity.
