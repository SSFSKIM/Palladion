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
  camera or both should expose different mistakes; the counts
  overlap. A changed depth at unchanged selected ID is reported
  separately, not counted as a changed pick. A wrong opening tick
  is invalid even if its pick happens to agree.
* Reverse reduction, saved label and depth traces, full lane rebuild
  and wrong-time solves are verification only. Output and audit
  payload sizes are not process peaks. A post-hoc comparison with a
  denser clock belongs outside the playback path.
