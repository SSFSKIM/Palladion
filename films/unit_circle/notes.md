# Notes, in the order they happened

- Read the guide and four examples. The guide has no picture of what a multi-scene film's shared code should look like when many scenes share one *moving* construction (the same circle with the same trackers). I made a class that owns trackers and returns live points. It is the first thing I would have liked to see in the guide.
- The guide says nothing about how fast rehearsed speech is, in words per minute. I had to guess the length of the film (9 to 11 minutes) before the first run. I wrote about 1,400 words.
- 19:4x Whole script written in one go before the first picture. Guesses made while writing, to check: that `P.Circle(radius=live)`, `P.Arc(angle=live)` and `ParametricFunction(t_range=(a, live))` all follow their values; that `X.where`/`X.maximum` are happy with a plain number in a place where I sometimes give a tracker and sometimes a constant; that `eq[:5]` on a MathTex is something I may fade.
- The guide shows how to pin an action to a word, but not what I needed most: a walk whose *stops* are pinned to several words in a row. I guessed `Sequential(Hold(), x.animate(run_time=(1.2, 5)).set_value(a).at(cue1).until(cue2), x.animate(...).set_value(b).until(cue3), ...)`.
- The table in the guide says an Arc may follow "past half a turn too"; it does not say what happens past a full turn, so I cap the drawn angle at one turn myself.
- 19:46 The first scene ran the first time and the whole picture was what I had meant: live circle radius, live arc angle, slices of an equation, all fine. Rehearsed speech: 42 words in 13.5 s, about 3.1 words a second.
- Scene `triangle`, first run: `NotImplementedError: Text 'hypotenuse' is turned, not by a quarter turn, so its extent is that of its glyphs' outlines, which the measure provider does not give yet (only the upright ink box): place and measure it before turning it, and turn it about an explicit about_point`. I had written `.rotate(40°).move_to(p)`, as in Manim. The message says what to do: `.move_to(p).rotate(40°, about_point=p)`. The guide does not mention it. All the other ten scenes built and drew at the first try.
- 19:53 whole film encodes, 10:09 on rehearsed speech. Draft kept (12 runs so far, 9 of them the first look at a scene). The film's results took longer than a minute to come back: 'rsync: error: poll: timeout'; the files were there all the same.
- First `--strict` pass: 11 findings, most of them fair: number-line labels that never enter the frame, a digit cut by the top edge for six seconds, theta crossed by the sides when the angle gets narrow, a grid line through "sin t". The off-frame ones come from an honest picture (a line that has no end), so I had to stop numbering it at 16 or 7 by trial.
- `mark(...)` makes every label of the film in one helper, and lint names that helper's line (film.py:102) for all of them; an `# lint: ok` there would be reported as unused in scenes that don't need it. So with helpers an acceptance has no good place. I changed the pictures instead.
- PROPERTY_CONFLICT when a FadeOut of an object began 4 frames before its FadeIn ended, because the two hung on different words. The message gives both lines and frames: easy. But I can't see such an overlap coming when I write cues; only the real word times decide, so it may come back with the bought speech.
- LateCueWarning: with `run_time=(low, high)` and `.until(cue)` I have to guess `low`; with rehearsed times it was too long by .03 to .27 s in four places. I lowered them.
- No fade between the scenes of a film ("a film joins its scenes with cuts"). I put a background-coloured rectangle over the picture at the end and the start of a scene. A `P.Film` option would be better.
- A word beside a number: `word.next_to(number, RIGHT)` centres the *ink*, so "up" (with a tail) floats above the number's line and "across" a little too. I shift each word down by hand (.05, .14). `P.Readout` would set them on one line, but I need the number and the word to come at different moments and my numbers stand in a column. For words in a row, `P.Grid(..., align="baseline")` did it at once.
- Number growing under `P.Indicate`: at the default 1.2 the minus sign of -0.506 runs into the equals sign. 1.1 is safe.
- Two lines on each other in complementary colours (cosine slid on the sine) look grey in a small picture. The lower one is now a wide faint band and the upper one a thin line.
- 20:15 to 20:25 the connection to the machine was slow and three runs' results did not come back ("rsync: error: unexpected end of file"), though the run itself had finished. I ran again.
- `ReplacementTransform` of "opposite over hypotenuse" into "height": the letters turn to rubble for half a second. `TransformMatchingTex` was better, but old and new words then crossed each other. I ended with three hand-made steps (fade out, move what stays, fade in). Only `--strip` showed this; the stills were all clean. The strip was the most useful tool of all.
- The storyboard is at its best for finding rests. In my film almost everything moves, and I found the slow stretches (a circle alone for 5 s, an arc standing still for 18 s) by cutting one picture a second out of the video with ffmpeg. A strip of a whole scene at a fixed step would have saved that; `--sheet` gives only 12 pictures.
- Number-line labels on a line that winds up: `label.move_to(live point)` just works, also through several turns. No trouble at all, the best surprise of the library. The winding itself is one formula (`Rim.thread`), wound part = Arc, free part = Line.
- What I wanted and did not show: the line bending evenly all along (like a hoop closing). A long line then leaves the frame anyway, and "thread on a spool" is easier to say. Laps lie exactly on one another because a drawn spiral would have a false length; that is why the second lap is hard to see, and only its labels and ticks show it.
- An angle past a full turn: I cap arcs at one turn or take `X.mod(t, TAU)`. With t exactly on a whole turn the mod may fall either way, so I add 1e-5.
- Where the wound line has a changing number behind a changing sign I had to know `X.where`/`X.lift`; the sign of the *constant* s decides which way the line winds.
- `P.Indicate` on a line makes it longer for a moment, so a length on screen is false for half a second (0:36 to 0:40 of `triangle`, 0:57 of `point`). I kept the growth at 8 to 15 percent. An "indicate" that only brightens would be right for a film about lengths.
- `--strict` accepted nothing by comment; all 11 scenes pass with 0 findings.

# Second round, after the editor's review (review.md)

- Round line ends: `mob.set_cap_style(...)` exists as a name but its body says it is still pending, and the guide has no word on line ends or corners. I draw the sides of the triangles as filled outlines with round ends (`rod` in film.py, twelve short curves whose points are expressions). It needed `P.VMobject(expression_points=True).add_cubic_bezier_curves`, which I only knew from `examples/circle_area/unroll.py`.
- Words and equations stood in two faces (`P.Text` is Noto Serif, `\text{}` in `P.MathTex` is the LaTeX face). All words are now `P.MathTex(r"\text{...}")`. The guide does not warn that a film with both has two faces.
- `scene.add(eq[0])`: "Glyph is a member of MathTex, which is not added with it: add the MathTex instead ... to show one member of it alone, add it in the timeline, scene.play(P.Add(member))". Clear message; done so.
- A film's `--strict` run stops on nothing: scenes with errors and scenes with findings all report in one go. Good.
- A cue takes the *first* place where its words stand. `v.cue("about")` was meant for "and about zero point seven two" and hit "What about seven?", so a number stood on the screen fifteen seconds early. `--strict` was clean, the storyboard's pages looked right (both moments are true pictures), and only one picture a second beside the words showed it. A note from the checker, "this cue's words occur 3 times, the first was taken", would have found it at once. I now run a small search over the script for cues that occur more than once.
- One rule for the golden arc, in one place (`Rim.walked`): the distance walked from zero, the lap the point is on thick, finished laps a thinner full ring. The flat golden line in `graph` is the same number.
- One circle through the whole second half: a film joins its scenes with cuts, so each scene ends by moving its circle to where the next scene first draws it, with the same strokes. The cut can't be seen. It needs a constant shared by two scenes (`NEAR`) and nothing else.
- An equation that is built up in steps passes through statements of its own: "7 = 2 pi" stood there for a second before "+ 0.72" came. The plus sign now comes with the first half.
- `--strict` finds labels cut by the edge of the frame on lines that run out of it. I number only as far as the line stays inside: 7 and 8 above, -1 to -4 below.
- Corners, second way (told to me by the guide's keeper, not in the guide): a `P.Dot` as wide as the stroke at each corner. I kept `rod`, since it was done and also serves for lines that lie on each other: the coloured lengths are wider than the white radius and lie above it (`z_index=1`), so no white fringe is left.
- Words beside numbers still need a drop by hand (.07 for "across", .12 for "up"), and it has to be found again whenever the size changes.

## The review, point by point
- a1 to a9: done as asked. a3 with the words the editor gave, and the point stands at 5.2 and creeps on while Pythagoras is said. a5: see the rule above; the table now ends on the arc from 0 to 1. a7: the circle starts with the words "Not about a triangle"; half a second of empty screen is left while the calculator goes out.
- b1 to b12: done. b1: the degree marks go on the arc itself, 1 to 8. b2: the sentence comes after the zoom, and the zoom stays, because .84, .48, .0998 are the evidence. b5: the cosine runs on to minus pi/2 first. b7: the triangle is twice as large, the graph has two rows, sine above and cosine under it. b8: at every join from 6:03 to 9:36. The film goes dark twice, after the title at 0:57 and at the very end.
- c1, c2: done with `rod`. c3 (the gap kept for a minus sign) is the library's, left as it is.
- Left on purpose: at 0:57 the title goes dark before the triangle comes in. It is the end of the question and the start of the answer, and there is no object to carry across.

# Third round, on the real voice

- 10:19 on the estimate, 10:01 on the bought voice, 9:58 after this round. No spoken word was changed (compared by a script against the version the speech was bought for).
- Two moves ended late (.03 s and .1 s). The messages gave the line and the amount; I lowered the least `run_time`, 2 to 1.7 and 1.6 to 1.3.
- What the voice changed was not the late moves but the rests. It speaks faster and pauses longer between sentences, so moves of a fixed length ran on into silence: the first winding 1.7 s, the mirror pair 2 s. Shortened to 9 s and 6 s in all. `below/all` and `hund/run` fit as they were.
- Long still stretches got something that the sentence itself names: at 120 degrees a "1/2" under the blue line and the calculator's old answer; at 210 degrees "across" and "up" become "left" and "down"; the old triangle in grey while "we stop asking about a triangle"; the unit 1 on the radius at "the only unit the circle knows"; a dot where the cosine starts; the point moves on while "one number goes in".
- Three pictures came too late or left too early for the voice: the open corner now stays until "Ask for the sine", "sin(100) = ?" comes at "strangest", and the place of 1 at "watch a".
- Making the second winding ease in and out put the label "8" at the frame's edge for a second; the checker found it. "8" now comes when 7 lands.
- "-3" in `below` is reported as cut for half a second: known false alarm, picture left. So `--strict` fails on that one line, and every other scene is clean.
- Working method: two pictures a second with the words said at that moment under each. The bought words' times are in the lock folders; no option of the library makes such a sheet, and for checking a real voice it is the one I wanted.
- Whether a take is misread can't be seen from the words' times.

## What still isn't good
- 2:32 to 2:42 and 2:46 to 2:55: the point stands still while the values are read. Labels change now, the point doesn't.
- 4:30 to 4:40: the same at t = 2, with only short emphasis.
- 5:20 to 5:24: the circle and the waiting line stand still from "What about seven?" to "So we keep wrapping".
- 7:24 to 7:28: the cosine is drawn in about four seconds, faster than the sine was, because its sentence is short.
- 8:45 to 8:55: up to 2 turns a second at 30 frames, so the point is seen in jumps.
- 9:10 to 9:16: the picture rests on the answer to sin 100.
- Winding many turns shows as a moving tangent and a counter; the laps lie on each other, because a drawn spiral would have a false length.
- `P.Indicate` on a length makes it longer for a moment (8 to 15 percent).
