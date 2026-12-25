# Shot 1, the storm: authoring record

Begun 2026-12-24 13:05Z. All times are the agent's wall time, on shared machines with loads of 100 to 200 (much of it is waiting).

## By ingredient

- **Ship** (library): Poly Haven `dutch_ship_large_01`, 34 m, 107,000 triangles, one mesh each for hull, rigging, sails. 5 min to choose; it wins over `ship_pinnace` because the pinnace has a rig of 60 objects with drivers that depend on each other in circles. What it lacked and was made in code: yards braced to the wind (vertices near each mast turned about it), the set sails cut out by "connected pieces below 13.5 m" and replaced by cloth, sheets, pennant, stern lantern, eight people of tubes 1.7 m tall, wet wood by darkening and gloss. The colours of the library are daylight colours: two tries at how dark.
  *An author needs:* parts of a library model by name ("the main yard with everything made fast to it"), and a word for wet.
- **Sails** (simulated by us): position-based cloth in numpy, 57 x 41 points, 8 substeps, head laced to the yard, clews on slack sheets, one parted; wind with gusts and running ripples. 17 s for two seconds of film. It worked at the first run. Rips and holes are a mask, not cut.
- **Sea** (code): three square tiles of a wind spectrum by FFT (512, 96, 17 m) with choppy displacement, turned against each other. First amplitudes gave no folding at all, so no foam: measured the fold (Jacobian) and set the threshold by its quantile instead of a number from a paper.
- **The great wave** (designed): a trochoid 350 m long with a sharpened crest; the top 24 m bent forward like a card, by place and time. The shape took minutes. Its edge took hours, see below. Later let grow by a sixth in the second half.
- **Foam**: laid down where the tiles fold, dragged by the wind, dying in 6 s and 2 s, saved 12 times a second (2 min of baking); then drawn as threads through a tile of cell walls of four sizes; streaks and spilled tongues on the great wave by noise in the water's own metres.
- **Spray**: every drop's place is a closed formula of its birth and the time; 1.1 million over the shot, added up into 12 depth layers that stand in the scene as clear cards. Drawn as tiny spheres it would be millions of objects; as layers it costs 1.5 s a frame and is free of noise. No other simulation needed: this is the part an engine could take over most directly (a density and a light, by depth).
- **Light through the crest**: not simulated. The width of the water behind each point, level through the wave, is known from the wave's own section; light = exp(-width / 10.5 m) times the glow's direction, added as emission. Looks right and is noise-free; a real scattering volume in a surface that folds over itself was not tried.
- **Sky** (generated pictures, $0.12): one still plate, then the same picture edited twice "one instant later" with lightning inside and behind the cloud; lightning is the difference of the pictures, in time. The three match shape for shape. Best value of the whole shot: one try each.
- **Haze** in the surface shaders, by distance and height: volumes were left out for noise and time.
- **Ship's motion**: heave, pitch and roll as heavy springs behind the slope of the water under the keel, plus four seas she drives into, keyed by hand (time and strength).

## What went wrong, and what it cost

1. **The grid the sea is drawn on: the most expensive mistake, about three hours on and off, met three times under three names.** First as comb teeth on the crest, then as fur or feathers in the foam, then as a pleated curtain on the curl's outer side. Blamed in turn: noise read along the lattice (true, a small part), lumps on the bent sheet, the foam's threads, froth raised by its threads, motion blur. The real cause each time: the camera's grid had 1,900 rows, of which about 250 lay on what the camera sees, 3 to 7 pixels apart; the rest stood behind the wave or were spread evenly by distance. Everything between two rows is smeared along the view. Found by projecting the grid and counting rows per pixel, ten lines of code, which I should have done at the first tooth. After it (0.8 to 1.7 pixels a row, same cost) foam, ripples and crest became photographic at once: no other single change gave as much.
2. Patterns that live in the water's resting metres are stretched about forty times by the bent top. Foam threads, thickness and ripples on the sheet are therefore measured along its surface.
3. The first crest was too green and lit all along: it looked like glass and small. Grey-green, with the clear green only behind the ship, made it large. (The coordinator's eye, not mine.)
4. As the ship climbed, the wave shrank beside her and the threat went. The wave now grows by a sixth through the second half. Seen only in the strip.
5. What the hull does to the sea was first placed in resting coordinates: on the steep face the hole for the hull lay metres ahead of her.
6. Bow water as one cloud saturates to flat grey. 1,100 jets, each with its own strength and way, read as water.
7. Cycles does not re-read a generated picture that changed between frames of one run: a new picture for each frame.
8. An error in a frame-change handler doesn't stop Blender: it drew a ship in an empty sky and ended well.
9. Splatting drops bilinearly left the pixel lattice visible as a weave. A place by lot within the pixel cured it, and the step fell from about 20 to 1.5 s.

## Numbers

A sheet of 2250 x 1900 points: 7 to 10 s on 4 free threads (85 s on the crowded GPU host). Sea bake 2 to 6 min once, sail cloth a few minutes once, both kept in `sim/`. Generated pictures: 3, $0.12. Spray: about 1.1 million drops over the shot.

## What an agent writing for Palladion would have needed to say or have

- A surface given anew for every frame, or a displacement by a formula with tables: "nothing from data can bend" shuts out this sea, the sails and the bow wave together.
- **Subdivision by the picture, done by the engine.** An author can't be asked to get mistake 1 right.
- A particle word: born here, with this speed, in this wind; seen as streaks, sorted by depth, lit from behind.
- "The light that comes through, by thickness."
- A tool that says "this surface has 5 pixels a row here": no eye can tell a coarse grid from bad foam.
