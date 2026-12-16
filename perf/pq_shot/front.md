# Can a producer actually stream eight exposure rows?

The first [exposure consumer](channel.md) held little state, but its
test harness still created the whole eight-step atlas. Here a producer
has to make every input row and hand it to the consumer **without reading
that atlas**, and pay for all eight simultaneous positions. Its independent
fresh control keeps the compact atlas and uses a scalar crossing sort
instead. The two approaches share placement, flattening and finite colour
semantics; the winding and exposure implementations differ. No renderer
keys or plan decisions are changed.

## Private numerical experiment

Use the same authored PDL positions grouped as eight synthetic steps,
not a claim about a scene shutter. [front.cpp](front.cpp) joins the
[strict winding derivative](winding.md) to the [bounded exposure
transfer](channel.md). The reference uses that same strict tie convention
in its independent crossing sort (`FRONT_STUDY`), not the inclusive one
in the earlier exposure control. Both use the standalone all-mask six-slot
model over a constant nonblack backdrop, no 3D. As before, the point
alphas participate in class identity even for a backdrop without a view.

The producer schedules one wake event per visible draw and step. Use all
four transformed corners of the path's control box to find a conservative
first row, with a guard row on each side. This test uses the finite
moderate coordinates of these PDLs; one row isn't a general proof for
unbounded floating-point transforms. Flatten on activation, sort
nonhorizontal segments of this draw by first contributing row, and keep
a set of live edge indices until their lower ends pass. New segments
join before generating the row; a whole draw's array retires immediately
after the last row it can touch. No clipping in x before winding.
The test asserts no activated nonhorizontal segment starts before its
wake and checks that all active sets empty at the end.

At one position and row the derivative produces ordered changes of the
64-bit coverage word per draw. Gather the row's events, sort by x,
maintain the current ordered paints and resolve once per interval,
including the labelled transmittances. Output spans of eight raw half
components; adjacent equal states coalesce. Consume all eight span
streams for that row by minimum next boundary, using the channel close
table and bounded mixed cache. Produce one line of linear float32 RGB
and packed RGBA8, then reuse the line space. No earlier output is read.

The diagnostic retained full reference programmes separately to verify
every span endpoint and half state, and the uncached reference reduction
checks every emitted linear channel and packed word. The maximum RSS
therefore includes both the reference and candidate; it is **not** the
residency charge used to compare them. On this route a sparse preview
request of a later row still owes finding the relevant draws. A geometry,
time or opacity change requires another sweep, as does a revision after
discarding all rows. There is no retained edit cache on this arm.
