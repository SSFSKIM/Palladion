# Suppress an exact repeat before stroke expansion

[The event candidate](events.inc) uses the five frozen [sparse
holdouts](skip.md). It does not skip evaluation: obtain both openings
and both sixteen-step display snapshots first. It changes how many
of their steps enter the ordinary overlay bridge, not the shutter
grid, expansion math, flatten tolerance or the rules for visibility.

Compare adjacent stored steps in this order: opening, display 0…15,
next opening, next display 0…15. A collapsed SDK step represents its
whole shutter. The [predicate](event_pose.h) checks ordered draw
fields before expansion, including effective transform, stroke scene
map, paint, owner, fill rule and resource or literal path identity.
A canonical colour key by itself omits owners. This proof only applies
under the same immutable package, resolver, view and settings. A return
after an intervening different step starts another run.

Expand one representative of each run using the [pinned bridge](events.cmake).
The prior strip may supply the next opening or first display step.
That does **not** transfer open shutter weights: seed a new accumulator
at display index zero, and submit any subsequent changes at their
original indices. If the entire pair is a single run and corresponding
snapshot bytes also agree, both sealed images and opening labels share
one allocation.

## Price and independent checks

* `eventPlan` separates SDK collapses, compared repetitions and actual
  runs. Field and vector bytes are logical two-sided comparison widths,
  not cache traffic. `eventSource builds` counts physical programs
  **including** openings. `skipWalk built` counts display events seen
  by a fold, even when the opening already supplied the program.
* `skipRank` compares paint-rank accounting on executed program pairs.
  `skipHalf` charges one shared transfer table for the pair. Neither
  is an effect of suppressing whole poses.
* After both seals a fresh full stock solve checks the outputs.
  `eventRankAudit` compares direct and rank-proof masks on *every*
  adjacent stored display pair, even those absent from live replay.
  `eventCensus` measures possible same-ordinal reuse on the remaining
  changed display transitions. It is not a cache. Geometry hits permit
  different paint or entity, and expanded points are counted per draw,
  not unique allocations or flatten segments. In particular, a static
  resource under a zoom may still have a different effective map.
