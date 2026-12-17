# always_redraw and become over the whole-set census (a run of the mirror, not an SDK build)

Scenes with a record and no error: 4,157 [5,582].

## Clock default

- MANIM_IDIOM:always-redraw fires on 1,928 [2,614]; first refusal of 1,549 [2,087]; the sole refusal (builds with it alone switched off) of 187 [255].
- Of the 1,549 [2,087] where it is first, with it switched off 187 [255] build; the next refusal, ranked: TIME_VARYING_READ:construct 545; MANIM_IDIOM:state (shape) 273; (builds) 187; bake:live-copy 119; admission:clause-2 78; MANIM_IDIOM:transforms 62; MANIM_IDIOM:hooks (shape) 62; MANIM_IDIOM:updaters 60 (scenes).
- become (Mobject.become, state family): fires on 176 [249] (110 [172] by the author's own call, the rest by name in the class source); the state family is first with become among its labels on 115 [150]; become is the state family's only label and lifting the family builds on 5 [6].

## Clock manim

- MANIM_IDIOM:always-redraw fires on 1,928 [2,614]; first refusal of 1,549 [2,087]; the sole refusal (builds with it alone switched off) of 161 [221].
- Of the 1,549 [2,087] where it is first, with it switched off 161 [221] build; the next refusal, ranked: TIME_VARYING_READ:construct 545; MANIM_IDIOM:state (shape) 273; (builds) 161; bake:live-copy 119; admission:clause-2 78; MANIM_IDIOM:transforms 62; MANIM_IDIOM:hooks (shape) 62; MANIM_IDIOM:updaters 60 (scenes).
- become (Mobject.become, state family): fires on 176 [249] (110 [172] by the author's own call, the rest by name in the class source); the state family is first with become among its labels on 115 [150]; become is the state family's only label and lifting the family builds on 5 [6].

## Size of the always-redraw scenes (exact clock's first-refusal set, and every scene the class fires on)

- always_redraw sites per scene (first set): median 3, p90 8, max 27 (n 1549); (fires set): median 3, p90 8, max 27 (n 1928).
- Most calls of one redraw site, i.e. frames it ran at 30 fps (first set): median 773, p90 1492, max 3508 (n 1549).
- Frame of the last play's start at 30 fps, a lower bound on the scene's length (first set): median 1333, p90 2013, max 3247 (n 1549).
- Not recorded by the rider: anchors per frame and the share of distinct outputs (a run with output fingerprints would be needed). The census ran every scene at 30 fps (the rider's settle()), not its own.

