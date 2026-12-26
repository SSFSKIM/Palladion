# "A shot of a few seconds": the guide's new section, tried on two authors

`C5-cinematic-3d`, 2026-12-26. [The reading of the wide set](2026-12-25-c5-wide-set-read-by-a-director.md) found that the guide says how each thing is written and nowhere how a shot is made. This page has what happened when it does, on the fifty-first's head (`a294acd576`).

![Above: the first round's author, who had an older guide. Middle: author one, with the section and the new defaults. Below: author two, with the section alone. At 0.8, 2.4, 4.6 and 7.8 s](2026-12-26-shot-of-seconds/statue.jpg)

## In short

1. **The section makes a better film.** Two fresh authors on the subject of the first round's weakest film, the Statue of Liberty: two blind judges preferred both new films to the old one, four votes of four, three of them "clearly".
2. **The default light and finish made no difference to these two.** The author who had them stated every lamp and most of the finish all the same. The judges split between the two films, each time "nearly". So the defaults are for whoever writes no light: a first draft, a chart in space, a hurried author. An author with ambition is reached by the section and by the example.
3. **Both new films have one fault that the old one has only in small:** plates fly straight through the tablet. The judges saw it at once. Neither author's report or notes mention it, though both looked at strips and the section had half a sentence on it. In the wide set it was three of twelve.

## What was tried

| | Guide | `P.stops`, `examples/found` | Default light, named lights, finish |
|---|---|---|---|
| first round (`perf/c11/wide-1.md`) | of `4b3ac101a7`, before the 50th | no | no |
| author one | the 51st's with the section | yes | yes, in its copy of the library |
| author two | the same | yes | no |

Same brief as the first round, plus one question at the end: which sentence helped most, and which misled. Authors and judges are Claude Opus. *One author each is one draw of the lot.* The guides differ by more than the section: haze, glow and the finish's words came with the 51st. Films: 1080p, 60 pictures a second, motion blur; 90 and 106 s each on an L40S beside other jobs, eight steps of the shutter because there is mist or glow in the air.

## What the judges said

| Pair | First judge | Second judge |
|---|---|---|
| first round against author one | one, clearly | one, nearly |
| first round against author two | two, clearly | two, clearly |
| author one against author two | one, nearly | two, nearly |

- *Best in author one:* the face that comes off like a mask with people on the stairs behind it, "which answers the question in one picture".
- *Best in author two:* "a statue with real weight and weathering, lit from within like a lantern under a painted evening sky".
- *Best in the first round's:* the double spiral of the stair, "legible from top to bottom". **Both judges miss just that in author two:** stair, iron and climbers glow alike and melt into each other. The section has a sentence on it now.
- *Movement,* a third judge, on eight neighbouring frames twice: would let the old film out, and neither of the new ones, each time for the plates in the tablet first.

## What the authors said and did

- **"Decide what the last frame shows, and let every second go there" is the sentence that both name first,** and `P.stops` second. Both used it for everything that moves, 17 and 10 times; neither used `scene.play`.
- **Nobody wrote a finish in a shader any more** (12 of 12 did in the first round): the camera's words were enough. And in both the figure is lit by its own sky: one author gave a drawn sky lamps that agree with it, the other let one picture be both.
- **Both films have the example's form:** close, the camera draws back, a light at the end. It suits the subject, but the section now says to take the form from the event. A second example of another form is worth more than a longer text: a camera that stands still while the light moves, say.
- Misled: `P.Haze` over a sky with clouds greyed all of it (a sentence now); copies of a material of one's own (the 52nd draws them).
- Wanted: a lens (52nd), light broken by what stands in it, light that bounces off copper, lamps on every storey ("a frame has room for 8"), a glow mirrored in the water.
- Both turned panels on and off by `full = float(lamp.power); lamp.power = full * P.stops(...)`. A lamp wants one word for how strong it burns now: `lamp.dim`, or `aim(illuminance=)` with a value.

## What follows

- **For the 52nd:** branch `c5/shot-of-seconds`, the section and `examples/found`. It needs `P.stops` (C3 builds it) and names `P.Scene(light=)` (`3d-light`).
- **A check for solids that pass through each other.** Our rule is that a checker comes for a kind of fault that agents who look at frames are seen to miss. This is one: 5 of 14 films by now, and in three of them the author doesn't seem to know. It would name two things, where they were apart before and one moves into the other by more than a small part of its size, with the frame where it is worst, and accept `# lint: ok` for what is meant. Boxes round the parts first, then triangles, at twelve moments a second.
- **Is the guide's sentence on the finish needed?** Yes, once, at the finish's own words (`C4`): what is there, and how to leave it out.

## The section and the example

They are on the branch, and in the guide once the 52nd lands. The example is a robot with a lantern in the mist, 91 lines, of which nine say what happens when. It had two of the faults itself while I wrote it: the small one left the frame as the camera drew back, and nothing new came after the giant's eyes.
