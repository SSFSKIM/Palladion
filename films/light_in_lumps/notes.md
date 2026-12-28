# Notes, as they happened

## 25 December, the smithy

- The picture tool: `--res` does nothing for the default model (always 1536 x 864). Google's model makes 4K but draws an ordinary comic-book smithy from the same words. The default model's first answer was already the film. Stayed with it. Consequence: every painting is 1536 wide and is enlarged 1.25 times at 1080p and 2.5 times at 4K.
- What makes this film possible: when a picture is given back to the model with "change only this, everything else pixel for pixel", it really does stay in place (a difference picture is black outside the change). So one painting can be had in several lights, in register, and a figure can be animated as drawings over a fixed room, with his own shadow and light already in each drawing. An in-between of two given drawings also comes out right ("60 percent of the way").
- So I do not wait for the library's rigs for the acting. The people are drawn animation: painted keys and in-betweens, held for several pictures each, over a room whose light and camera move at 60 a second.
- The guide says nothing about showing a sequence of drawings (a "flip book" or exposure sheet). See below for what I did.
- First key frame asked with "Klaus-like" light in plain words, twice on the default model and twice on Google's. Default model at `--q max` (13 cents) gave the picture the whole film hangs on, `key1_s2`. All other drawings are edits of it at 4 to 6 cents.
- Cutting a figure out of a drawing: the difference to the empty room. The model shifts parts by a pixel or two, so the difference is taken as the least over shifts of 2 pixels. Scraps of wall come along and do not matter (they are the same wall), except where the light differs: at 24.5 s a dark scrap stood by the smith's hand after the splash. Now only what is brighter than the room counts there.
- Two mistakes of the model that must be looked for each time: it gives a man two bars, or lets him hold the hot iron in his bare hand. Both happened in scene 8; redrawn.

## The library, scenes 1 to 4
- There is no way to show one of several drawings by number. An `ImageMobject` a drawing with opacities would do, but not with a light that acts on all of them. I put all drawings of a figure in one large picture and let a shader (`IFrameEffect`) pick the cell. `Drawings.act` in common.py is my exposure sheet. A `P.Drawings([...])` with a number to animate is what I missed most.
- `ShaderEffect(light=...)`: "'light' is a name every object has, so give that field in values={'light': ...}". Clear message. Same with `fade`. I give everything in `values=`.
- `zoom.animate(rate_func=...).until(v.end)` : "TIMING_CONFLICT ... interval 'AnimationBuilder' lasts at most 1 s". An action with `.until` needs `run_time=(least, most)`. The guide shows the form but does not say that it is needed.
- `AnimationGroup` refuses an elastic run_time; give the actions one by one.
- A shader has no `sampleCubic`; I wrote one, as the paintings are enlarged.
- The effect draws the whole picture and adds what lies under it (`+ colour.rgb`), so that the library's texts show over it. Texts then get the same glow and grain as the picture, which I like.
- `P.set_theme(font=...)` is per scene. Units in a `Readout` given as a plain string are set in another face than the number; give them as a `P.Text`.
- `--encode` in rehearsal writes `<name>.rehearsal.mp4`, not `<name>.mp4`. The guide does not say so.
- Sound: `scene.add_sound` is not in the guide at all; I found it in the public help. No synthesis, no loops, no fades, no pan, no gain that moves. All sounds are made with numpy in tools/sounds.py.
- 4K, looked at in a crop at full size: the paintings enlarged 2.5 times by a plain cubic were soft. Now the shader draws edges together (it moves the place it reads up or down the slope of the light) and lays fine brush strokes along the forms. At full size it now looks like paint on a larger board. Nothing had to be painted again. It is `cubic` in paint.slang.
- His head now follows her as she runs in; two more drawings.
- "hump.slang:130: error SHADER_SOURCE: reads a value that was never set." The line calls a function of mine that other shaders call without complaint. I gave the array a start value, took the array out, held the coordinate inside a range, took a `pow` of a possibly negative number out: the same message each time. Went round it by calling a simpler function there. The message names the calling line and not the line in the included file, which cost me an hour. Files as they were: faults/hump.slang, night.slang, paint.slang (run s2.py with them).
- The other shader messages are the best I have met: "returns what is no number (NaN), from smoothstep between two equal edges in line 78 (at pixel 320, 180 ...)".
- Scenes 6 and 7 are one shader with about 40 numbers that the script moves. All ticks and all lumps come from one list in s6.py, so what is heard is what is seen.
- Millikan's six points, read once more: figure 6, page 373 of the 1916 paper, scan at fisica.net, drawn at 300 dpi and measured by program: the centre of each small ring against the zero line, 30 small squares (322.8 pixels) to the volt. 546.1 nm: -2.05 V; 433.9: -1.49; 404.7: -1.30; 365.0: -0.92; 312.6: -0.38; 253.5: +0.52. The board has -2.07, -1.49, -1.30, -0.94, -0.39, +0.52. So two points move by 0.02 eV; with the same shift of 4.34 V all lie within 0.04 eV of E = hf, 6 pixels at most. The figure's box says 6.56; 6.57 in the film is his summary's number.
- A wrong picture that no message told of: `pow(x, 5)` of a negative number is NaN here, and one NaN pixel, spread by my own glow, made the whole frame white (scene 2, 1.4 to 2.6 s). The checker samples a shader at some values but had not met this one. Every `pow` of something that can be negative is now a product or held at 0.
- Previews of a scene, a quarter of a minute in the afternoon, took one to six minutes late in the evening; a video waited from 23:00 to 0:30 and then ended at the 3 minutes that `../run` asks for. Now asked with C10_LIMIT=14.

## What stands otherwise than on the board
- Scene 5: he starts with the strong spark and the cut to the faint one, not one long pan: at the size of the room the faint spark is two pixels.
- Scene 3 and the blue smithy are one scene, so that the voice goes on over the flood.
- Scene 8: the red lumps fall from above and pile up.
- "SHADER_COMPILER: the shader compiler ran out of its time as it compiled "Zinc"", three times running on a busy machine. I made the shader smaller, split it in two, then in three; nothing helped until I took a field `float4 many[240]` out of `Params` and gave the same table as a small picture (`Tex2D`, uint8, 16 bits spread over two channels). Then it compiled at once. With 160 rows it had still compiled, slowly. The guide says "arrays of them" are allowed and gives no size. What I wanted: a table of numbers for a shader, `P.Rows` or a float array as a `Tex2D`.
- The same, exactly, for whoever looks into it. In the draft (draft/zinc.slang, 255 lines, lines 23 to 30) `Zinc.Params` held 2 textures, some 15 float2/float4 fields and these arrays: `float points[6]; float4 first[24]; float4 many[160];`, and `eval` walked them: `for (int i = 0; i < clamp(p.count, 0, 160); ++i) { const float4 e = p.many[i]; ... }` (line 207; also lines 145 and 234). With `many[160]` it compiled on palladion-eng6 in the afternoon (a first preview 34 s in all, compile included) and failed on the GPU machine in the night (the whole-film run, before 02:49). With `many[240]` it failed on palladion-eng6 each time: five runs from 00:57 to 01:26, each 115 to 320 s until the message (that is the whole run; the compiler's own part I did not measure). Among those five runs were the shader made smaller, in two parts and in three parts with the array still there: so parting it alone did not cure it. With the array as a texture and three parts the next run took 39 s in all (01:29), and so it has stayed. I have not tried one part with the texture. The small case: faults/array.py and faults/array.slang, one loop over `float4 rows[240]` and nothing else: failed after 207 s (01:37).
- An array given to a `Tex2D` must be uint8. A picture of floats would have saved the packing.

# Step 4, reviewing. All above was found with the library at fd4a9dbbbc; from here on it is af942eaec4 (26 December, about 02:00).
Faults, with the scene, its second (estimated speech) and by what I found them:
- zinc 18.8 to 23.7 and 60.1 to 65.5: two silences of 5 s. Found by lint (DEAD_AIR). It says "nothing on screen changes", which is not so, the electrons fly there: what a shader moves lint does not see. But the silences were too long; the second came from a clock of mine that held the scene. Shortened.
- hertz 10.5 to 18.2, 22.3 to 27.1, 37.6 to 42.5: silences of 5 to 8 s. Found by lint. Reason: my slow way in was an action "until" a time after the speech, and so held the scene. Now it is a number that follows P.time().
- night_ 18.7 to 25.5: 7 s without a word on the way from the embers to the hearth and out into the room. Lint. Shortened to about 4.
- smithy 0 to 6.5 s, "nothing on screen changes": meant (three hammer blows; shader again).
- zinc 33.0 to 38.0: the label "1.9 eV" stood in the middle and the red bars ran over it. Found on the storyboard. Now a mark on the side with a dashed level across, which says more: no red lump gets higher.
- zinc 65 to 70: "E = hf" touched the line of phi. By eye on a still. Moved down along its line (and in night_, which begins with it).
- zinc 70 to 76: Millikan's six points were too small to be the proof they are. In motion. Larger, with a dark rim.
- zinc 9 to 27, writing over the frost flowers too faint: storyboard.
- hertz 21.9: my strike came 0.13 s before its own sentence could begin (LateCueWarning at each run). Now it begins with the sentence.
- old 19 to 26: "what the old theory says" was lost on boards and files. In motion. Now one line at the foot, in one place through all three shots, with a shade under it.
- hump 28 to 40: the picture stood still for 12 s while "every colour together" was said. In motion. Now the colours stream up into the white disc.
- smithy, night_: the comment `# lint: ok` must stand at the statement the message names; in smithy that is a helper in common.py (`sheet`), because the last thing that moved is made there. Took one more run to learn.
- night_ 20.18: one single frame (1211) flashed orange: the old picture was added to the new one for the frame between "the new is fully here" and "the old is switched off". Not seen on any still or sheet but one, by luck, of a sheet at 2.5 frames a second; then found for certain by a few lines of my own that look, over the whole video, for a frame unlike both its neighbours while they are alike. Neither lint nor storyboard looks for this. I would want it as a check of the finished video ("a frame that stands alone").
- hertz 17.3: the box was over the knobs in two drawings, too few for hands so near. In motion. A third drawing made (5 cents).
- night_ 23 to 40: seen small, the girl looked undressed: her light dress and her skin are one tone in red light. Found on the storyboard page (small pictures show what big ones hide). Now her father's big coat hangs round her. Painted twice (night, dark), 10 cents; laid on all twelve drawings by program, each time in that drawing's own light (tools/art2.py).
- For the night scene's opened page 3: the last picture is nearly black, meant.
- Sound, what I wished for: a gain that moves (the wave's hum should swell with the lamp; I made two files with the swell drawn in), fades in and out, a loop (the fire is a long file), place left and right (the sparks sit at the left), and that sound steps back under speech by itself. All sounds are files made in tools/sounds.py, 40-odd of them. Nobody has listened: levels only measured.
- Lint does not see what moves inside a shader effect; for a film that is all shaders its DEAD_AIR means "no words", which was still of use four times.
- What I never used: P.Drawings and "Glow, colour and grain of the whole picture" came when my own stood already; changing over would gain nothing in the picture.
- Levels measured scene by scene (ebur128, 3 s windows), without speech: the crowd of ticks in zinc 54 to 60 (-18 LUFS), the roar in old 18 to 24 (-21), the two chords in steps 30 to 33 (-22) lay as loud as speech would be. Taken down by 3 to 5 dB. To be measured again against the real voice.
- night_ 35 to 38: the steam shrank down into the pail as it ended. In motion. Now it lifts off the water and thins as it rises.
- hump 31 to 40 at 4K: a hair of moire along the red edge of the stream; not to be seen at 1080p. By eye on a 4K still. The search for each ray's colour now takes 12 steps instead of 5 and the edge is soft. 4K stills of zinc, hertz and night_ hold: letters sharp, paintings like paint.

# The stranger's list (viewing/draft/faults.md, 78 rows)
Read only after my own review was finished. S = the stranger saw it, M = I had seen it too.
What both of us saw (S M): the label of the old theory lost in the blue room; the silences and stillness in hertz; "zinc, in a vacuum" and "electrons out" unreadable on the leaves; "1.9 eV" with bars running over it; E = hf across the line of phi; the long still picture in hump; the last picture almost black; the electron volts note.
What I saw and they did not: the single orange frame in night_ (they call the same second "a band of hard squares"); the girl who looks undressed at night; the points of Millikan too small; the steam that shrinks downward; the moire at 4K; the box over the knobs in two drawings only.
What they saw and I did not, and it is the greater part: that the old theory was said and not shown. I knew what the bar of lines meant, so I did not see that nobody else could. No tool told me either. A stranger is worth more than all my checks.

Row by row (seconds of the draft):
- 3.8 girth: mended. The thin drawings are stretched at the belly, in the shader.
- 9.8 cloth from nowhere: mended, one new drawing, he pulls it out of the apron.
- 12 the pale arm: mended, warm as the rest of him. The soot at its edges stays: it is what he wipes off.
- 12.5 the daughter: mended. Four new drawings of a real walk, with a face; she comes out from behind the door post.
- 15.8 he looks past her: mended (the lower look I had drawn for the scene after).
- 23.2 the strap: left. She has pulled it up between two shots; to paint it down in twenty drawings would cost more than it gives.
- 24.8 the mug: mended, it is in one place.
- 44.7 jump of the bar: mended, the same edge as in the scene before, then it becomes round.
- 52.6 the wiggle in the hump: mended, the wave goes out before the hump stands.
- 55 what the picture measures: mended. "how fast it shakes" to the right, "how much light" upward, large; and the sentence now says "see how much there is of each".
- 61.5 x1,000 against one in ten thousand: now "drawn 1,000 times taller". Two different things, named as two.
- 64.7, 66, 89 the hump that does not grow, the silent scale: mended. The hump now really grows beside the iron's own; when it would leave the picture the picture draws back, and level lines come down that are named: the iron's peak, 10, 100, 1,000 times.
- 74 fourteen still seconds: mended (colours stream into the disc; her arms are shown when they are spoken of).
- 88 the old theory: made anew. First the curve, with the words "more of it than of anything else"; then why: one way to shake, as a string that shakes; a faster one; faster still; each gets the same glow; then all the ways there are, 1, 4, 9, ... 256 of them, piled up at their place: the piles are the curve. The numbers are true: ways go as the square of the frequency.
- 99.6 the curve pulled sideways: mended by the piles and the level lines.
- 99.5 the cut edge of the glow: mended.
- 106 the statue: mended, a second drawing (he flinches) and a tremble.
- 106.5 the label: mended twice, now large, at the foot, in one place.
- 118 "Berlin, 1900": written now.
- 121 the hanging leaf: mended. The pen: it moves now. The seasons: each has another drawing of him, the last grey.
- 128.7 corners in the curve: mended.
- 129.8 the ladders: made anew. Under each ladder is its string; a bright line shows the heat there is for each; those that cannot pay one step fall still. A new sentence says it.
- 133.5 E = hf: larger, level, stays to the end of the passage.
- 134.9 the scale: level line instead.
- 142.7 the two curves: the red one is called "measured" from the start, the other is pale; they meet on the word "exactly", and there is a breath of 1.7 s.
- 143 the bright ultraviolet: mended, no edge is drawn where the curve is zero.
- 154.7 the unit: large, clear of the line.
- 156.7 eighteen times what: the 0.3 is gone; 0.1 eV stays as a level line while red stands there with "18 times as much".
- 157 0.3 eV crossed: gone.
- 161 the one try in a hundred million: gone, the red post stays empty.
- 179 strip of autumn above the summer: mended.
- 180 Einstein without a face: left, meant. He is the voice of an idea here; another portrait would stop the light.
- 185 the dark star: mended.
- 191 Hertz: he blinks, turns to the small spark; the wait is shorter.
- 199 the caption: large, stays longer.
- 201 the floating plates: mended, an ebonite bar carries them, in all drawings.
- 208 balls in the empty box: mended.
- 207 "it shrank": it now shrinks on the word and does not go out; going out is kept for the glass. That the box hides the knobs: left, it is Hertz's own box, open to us.
- 214 the casket: mended, that drawing is out.
- 217 glass: said now ("a pane of glass, which lets no ultraviolet through"), and it stands across the way of the light.
- 224 grey platinum, grey patches: mended. My own shader held back what had no colour, and white has none.
- 231 the standing shadow, blank pages: two new drawings.
- 236 no small spark, nothing arriving: mended, spark, rings of light, electrons.
- 238 no pail: mended, a new painting, rim and handle.
- 241 the writing: moved up beside the light, larger, darkened behind.
- 255 electrons stop: they go on as long as the lamp does.
- 266 the pit: said now ("Draw the zinc as a pit, as deep as the price of leaving it").
- 272, 286 (three), 287: mended; the joules are gone.
- 290 "some start deeper and keep less": said now; the dashed line is called "the fastest"; the dial is large and called "brightness".
- 295 electrons over 4.3 eV: they start further in.
- 301 change the colour: mended, eleven colours rise one after the other, and only what stands over the rim flies, the taller the faster.
- 311 mended before. 313 sodium: said now, and written with its number.
- 324 Millikan's number: both numbers stand side by side, large, more than 4 s. The "oven" is gone.
- 332 zinc and skin: larger, one above, one below the line; "the iron's heat" and "the Sun's heat" in the middle under the axis.
- 339 sparks through E = hf: it leaves when the Sun comes. 340 the capsule: mended.
- 349 the squares: mended (lone frame and seams).
- 357, 358, 361: a drawing between; then he holds the bar well away, then turns and smiles at her.
- 364 the funnel: it wavers now. 365 the coals: they stay. 368 the dark: lighter, and a fade.
Pictures bought for this pass: 22, 1.01 dollars (7.88 in all).
- Library: a text that fades in, fades out and fades in again, in a scene whose picture is a shader: "MANIM_FORM_UNSUPPORTED: ShaderEffect 'Study' has no paint_rank", named at the line where the shader is made, which has nothing to do with it. Cost me twenty minutes (found by building the scene up sentence by sentence). A second text of the same words went round it. (s4.py, `fit` and `fit2`; take fit2 out and play `P.FadeIn(fit)` again to see it.)
- Seen by me on the new whole film (two pictures a second, start to end), after the stranger's list was worked in: the first ways to shake were as small as postage stamps, at the hinge of the film (now three large strings in the middle, which then go to their places on the axis); the strings under the ladders too small (now four times the area); "the fast ways fall still, and the curve bows down" was said over a picture that stood still for 4 s (now it moves on the words); the pit stood empty while its depth was spoken of (now it is measured); electrons over "4.3 eV" and "the fastest"; "40 times as much" on the line; embers in the note on the electron volt.
- The still sentence said "more heat than it will ever get". Untrue: now and then it does. Now "far more than its share of heat".
- Storyboard with `--every 3`, all 18 pages opened (26 December, afternoon): nothing new but "with steps of this size" that brushed "100 times" (seen in the video at 168 s) and "4.3 eV" against its column (zinc 51 s). Both moved.
- An edit of a spoken sentence broke a cue (`c2.cue("costs more")` after the words became "costs far more"). The library stopped with a clear message; but the whole-film video that was drawing meanwhile had the old files, so a broken scene can hide behind a good video. Lint after every change of words.

# On the real voice (26 December, afternoon; the tree of c10-films-51b)
- With bought speech the scene files alone say "speech UNBOUND": the takes belong to the script that was given, film.py. So now always `../run film.py --scene X ...`. The guide does not say that a take belongs to a script's name.
- The voice is quicker than the estimate: 402.8 s became 381 s with the same script. No cue came late, lint had nothing to say. What the estimate could not show: the voice leaves only 0.35 s after a full stop, so sentences of two different thoughts ran into one another. Rests added where a picture has to be seen (after the hump, the white disc, "never comes down", "enough to kill him", "a cup of tea", E = hf, "exactly on what was measured" 2.4 s, "The same number: h." 3 s, the last sentence 2.2 s).
- The letter h came when the word h had just been said (it hung on the end of the take, and every take has a third of a second of silence at its end). Now it comes on the word. An `.end` is not the end of the words.
- The crowd of ticks lasts 9.5 s, the sentence 9.6 s: fits, by luck. The falling tone reaches its low note 0.1 s after the curve locks.
- Margins: a small helper in common.py (`inside`) moves a writing in when it stands nearer than 96 pixels to a side or 66 to top or bottom. Lint tells only of text past the edge, not of text near it; a margin as an option of lint is what I wanted.
- "how fast it shakes" now stands in one line with "infrared" and "ultraviolet"; the magnifying glass first covered it there, so the line is spread out.
- Sound against voice: no gain that moves in the library, so tools/mix.py writes each noise as a file of its own with the gain drawn in: 15 dB or more below the voice where someone speaks, forward in the rests. It needs to know when each sound and each word comes. The storyboard's table of actions gives the sounds; for the words I had to work it out from the quoted words in that table and the times in the locks. A plain list of when each narration begins would have done. `P.duck` or "under speech" as an option of add_sound is what I wanted most of all in this film.
- The ticks of the crowd are one file now, and an electron that starts deeper has a lower tone; none is higher than the first.
- A quiet room with the film's low D under the drawn scenes, so that they are not dead between the words.
- Found on the first whole film with the voice (one picture a second, start to end): Hertz sat down to write, stood again for half a second and sat down once more (a pose of mine stood at a second after the start of the sentence, the next at a word; with the quicker voice they changed places; no message, since neither is late). "with steps of this size" touched "the iron's peak" just before the curve locks. "one electron volt" touched the line. "Planck, from the glow" touched the line's glow. All moved.
- Measured on the finished video, with the voice taken out by the takes themselves: every take stands where the captions say; the library makes the whole mix about 5.6 dB louder.
- The end: keep/film_v6.mp4, 389.5 s, with film_v6.vtt. All ten scenes pass --strict on the real voice; no stray frame. To change a time: edit, `tools/boards <scene>`, `tools/py tools/mix.py`, then draw. (tools/mix.py must run again whenever words or rests move, else the noises come forward in the wrong places.)
- The last lines are now three takes and "The same number: h." its own, so that the rests can be placed (0.7 s before "There is light enough", 1.05 s before "There is no lump big enough", 1 s before "The same number"). Spoken alone, a short sentence also comes slower and lands better. For the next film: every sentence that needs air before it gets a take of its own from the start.
- A run with --scene writes its requests to out/requests.json; only a run of the whole film writes out/<scene>/requests.json.
- keep/film_v7.mp4, 391.1 s, with film_v7.vtt: the version with the five new takes. -14.5 LUFS, highest peak -0.2 dB (ffmpeg, on the mp4). No stray frame. The old takes zinc "same" and night_ "stand" still lie in their lock directories, unused.
- Left as it is, seen in v7: a level label crosses something for about half a second while the scale moves (73 s, 85 s near the Sun's temperature; about 166 s "100 times" on the curve); the hump stands nearly still from 52 to 58 s.

# v8 (27 December): the other day, and the stranger's list on v7 (viewing/lumps/faults.md, 84 rows)
What was made anew:
- 2:15 to 3:15. First one slow way to shake, large, and beside it its share of heat as a block of orange; its steps come one on the other and fit; the heat goes over slab by slab and the string shakes. Then a fast one at the same scale: one step six times as high as the same share; the heat is laid at its foot, is not enough, goes back; the string stays still. Then seven in a row, the line through their tops, E = hf, and each letter gets its name as it is spoken. Then the steps go to nothing and the old curve climbs; they grow and it bows; near, one white curve comes down at a fixed scale onto the red measured one. Then "how much light" leaves the upright axis and "the price of one step" comes. The iron's fire stands in a column of its own, left of the colours; red has its tries counted to a hundred million. Six new takes, 432 characters.
- 52-58 s: a hand comes into the warmth no eye sees; long slow waves go to it and its palm glows.
- Einstein has a picture, a place and a year; the followed lump is swallowed: a ring in the dark takes it and is lit.
- Millikan has his laboratory in Chicago: he shakes his head, draws the magnet along the tube, the knife shaves the sodium, the wheel turns it to the light. Ten years later the points come on his squared paper, the energy left over against how fast it shakes, beginning at the price. He blinks, and smiles crookedly. The ink becomes the glowing line; both sides of the triangle have their names; h stands at the slope.
- The end: she blinks, he smiles at her, she looks up, he nods; she starts at the hiss; in the dark she turns to the stars, he comes and lays a hand on her shoulder.
Mended rows: his blows 3 dB softer; larger figures at the bar; her walk covers ground; her burn is seen in the forge; the title comes after the sentence; two beads ride on the wave, one slow, one fast; the waves go before the iron's light is sorted; iron and Sun named; "10 x the iron"; an ultraviolet beam from the curve to her arms; the word "measured" gone before the curve comes; the old curve waits until "climbs"; the big boxes stand without axes; piles in the colour of their light; "if the old theory were true", larger; the pane is a pane; electrons named; zinc writing readable; shorter wait at the electrons; the count starts again through a fade; "energy" on the wall of the pit; 1.9 eV readable and at the height of the bar; the price line goes across the whole pit; the thin second line is gone; the electron leaves on "leaves"; "the rest" instead of K max; lumps violet, electrons white; no red smudges; red, orange, green, blue, violet; both axes named on the line; "sodium: 1.8 eV, as he measured it"; the numbers further apart, "today: 6.63"; E = hf stands still; zinc and skin with their numbers, clear of the lines; red lumps fall from their own 1.9 eV onto a heap and never come near the band; the rag lies on the anvil from the first; no bar beside her face any more; the pail does not glow through; the last picture lighter.
Not followed, and why:
- Black between the blows (0-6): meant; the stranger calls it a fine idea.
- He goes from pose to pose (9.5, 372): drawn on twelves with few drawings; more of them would be a new purchase for every pose. The last scene has seven more.
- She looks another girl near (17.6): the near painting stays; only its hair differs.
- He laughs while she cools her arms (26.8): meant as warmth; the voice has just said nothing sad, and he smiles at once.
- Six seconds of the bar (34): the sentence needs the ear; the title now follows it.
- The lens says 1,000, the voice one in ten thousand (60): both are true, and the lens must say how much it enlarges.
- The summit stays at one height while the scale shrinks (71): the levels fall, now with names; a growing summit would need ten thousand pixels.
- White to black (124): meant; "Something stops it."
- "Measured" is a smooth line without points (166): I have no readings I can vouch for (facts.md).
- 18 and 40 against 0.1 (183): the voice says "about a tenth"; 0.103 on the screen would say more than it can mean.
- Planck changes by dissolves (195): time passes between them.
- Hertz's shadow (226); the ring comes in one jump (236); brass becomes zinc (247): small, and each would cost paintings.
- Waves at 247 after lumps at 205: it is what Hertz could think; the lumps come back with "But an electron gets one lump".
- No lamp is drawn over the zinc (252): the voice names it.
- Not one is faster (305): shown by the line none crosses; speeds on the screen differ little because the energies do.
- An arm fills the picture (368): it is the way out from the coals to the room, one second.
- The iron's glow differs from drawing to drawing (374): each was painted in its own light; seen only when they are laid side by side.
- Ends in black without a title (390): meant.
- Seen on the first whole film_v8 (two pictures a second, start to end) and mended: "1,000 x the iron" over "the old theory"; "the iron" beside the Sun's disc; "measured" crossed by the falling curve; "0.1 eV" struck by the infrared runs; "the iron's heat" 61 pixels from the edge; the last picture still too dark; the twelfth bar stopped short of the line; the sixth point lay beside Millikan's sheet.
- A shader that adds the picture below "when it stands wholly" and asks for that with step(0.999, on) does so a frame or more before the end of a smooth fade: one bright frame. My `Steps` asked at .98 and had it for a quarter of a second. Now .99999, and the picture below goes off just when the fade ends.
- pow of a number that may be negative (zinc.slang, the electron's tail) is written as a product now. The library as it is here let it pass; the next one refuses it.
- A crack's first millisecond went to +2.6 dB in the finished mp4 though the library holds its mix at -1: the packing to AAC adds it. The cracks are rounded off in tools/mix.py.
- ssh to the drawing machine dropped once in the middle of the whole film, and the machine had been started anew: the half-drawn film was lost, nothing else. A whole film that can be taken up where it stopped is what I wanted.
- The storyboard leaves the pages of an older, longer board beside the new ones; twice I looked at an old page. Look at the time of the file.
- keep/film_v8.mp4, 426.1 s, with film_v8.vtt: -14.7 LUFS, highest peak -0.8 dB, no stray frame (searched for 1, 2, 3, 6 and 15 frames that stand alone). All ten scenes pass --strict --lint. The sources of v7 are in keep/v7_source.
- Left as it is, seen in v8: the white curve goes through the little ladder "one step" twice, a quarter of a second each (184.5 s, 185.5 s); one pink patch at her neck when she turns to the stars (416-417 s); his poses at night are still few.
- Pictures for v8: 3.39 dollars of the 5 allowed (11.27 in all). Speech: 432 characters.
- The first try of the last whole film ran into the runner's own limit of 90 minutes (rc 124), the second went through in time.

# v9 (27 December): the second stranger's list on v8 (viewing/lumps8/faults.md, 28 rows)
Mended:
- Night scene, every drawing looked at enlarged: the second left hand by the hammer, the cut-off cloth, the third arm and the patch on her sleeve, the pink patch at her neck, the bar that swam in the pail, the lost tongs, the specks between the stars. Seven of the paintings were painted over from the ones that were right (tools/art4.py lays them in), so that nothing else in them moves.
- 2:40-2:54: a way whose step is above its share is dark, outlined and still, its share an empty mark at its foot; when the steps shrink, each lights up in the moment its step fits. h shrinks in E = hf while they do. The row is now 5, 22, 47 ... 149 THz: the second way pays with one step.
- 3:01-3:07: the steps grow to a fifteenth of their size while the picture stands still, and the curve is seen to bow, large. Only then does the scale change, and it says so: the named lines (1,000, 100, 10 x the iron, the iron) go up, and the crest carries its own count, 222, 110, 29, 6 x the iron, until it lies on the measured one.
- The list under E = hf has even lines and stands clear of the slanting line.
- The ladder is named "the size of the steps", and h is written at it on "one size of step".
- 3:24: the infrared that is bought stands exactly at the 0.1 eV line (25 THz); "18 times the iron's heat" and "40 times the iron's heat" are written.
- 5:16: the law and the sum stand by themselves, away from "4.3 eV". 5:20: the ultraviolet lumps stay pale lavender when they are many; the light is darker behind the writing on the red stripes.
- Millikan's sheet is empty first; the labels on it are darker on a lighter shadow; "today" has room. "100 x the iron" stands under its line, away from the Sun's temperature. "The price of one lump" is written at the axis when the heap of heat comes back.
Left, and why:
- He goes from pose to pose (9, 28, 404-418): drawn on twelves with few drawings, the manner of the whole film.
- Thirteen seconds of the bar (35-48): the question is asked there, and the title stands in it.
- "The faster the light, the more ways" is said, not shown (108-116): to show it needs waves in a room, lying in three directions, half a minute more, and new speech.
- Black with one red dash (128-132): meant; "something stops it".
- "Fall still" may be heard as "fall, still" (180); "size" becomes "price" (192); the line begins at the price of leaving, unsaid (356): each asks for new speech, and the picture says it (the curve bows down; the axis changes its name; the turned label).
- The dive through the copper ball (274): one second, on the way in.
- The last point near the sheet's edge (357): the five colours are the ones the film has used, and the line needs its length.
- "how much faster it shakes" in the triangle (364): it has to stand at that side.
- The heap of red lumps along the colours (393): the ground there is a floor; the lumps have to fall somewhere, and the voice speaks of their height.
- Pictures for v9: 0.42 dollars of the 1.50 allowed (11.69 in all). No speech.
- keep/film_v9.mp4, 1920x1080, 427.2 s, with film_v9.vtt: -14.7 LUFS, highest peak -0.2 dB. Gone through as pictures, two a second, start to end; what stands alone for 6 or 15 frames is Hertz's sparks and the smith's laugh. All ten scenes pass --strict --lint. The sources are in keep/v9_source, those of v8 in keep/v8_source.
- Left as it is, seen in v9: an ember now and then flies through "0.1 eV" (204-209 s); the law crosses a bar for half a second on its way up (318 s); "100 x the iron" passes under the count at the crest for half a second (185 s).
- The whole film at 1920x1080 took 3 hours 18 minutes on a busy machine (twice as long as the notes above would say).

# v10 (28 December): the sound made anew (the picture is v9's; the mug in the girl's face is gone)
Heard for the first time by a model that hears. The sounds I had made from numbers were the fault: whistles, bells, clicks, gusts, crickets like an alarm. All of them are out.
- Now there are recordings (sound/real, made with the sound tool; one take each, a second only for a named fault): hammer blows, forge, birds, field, pail, blue flood, rain, clock, single sparks, a pane set down, a nib, a far pump, a knife, pencil dots, crickets, the iron in the water.
- What is abstract (humps, steps, lumps, colours, electrons) has no noise of its own any more. No steps for the girl either: the first take sounded like shoes, the second was refused by the maker of the sounds, and nobody misses them.
- A score of eight short pieces, a piano and a cello in one room, all on D: the cello with the title; low strings that climb with the old curve and are full when the light floods the smithy; Planck, whose piano answers when the curve lies on the measured one; Hertz; the lamps; the pit; Millikan, where the cello sings on "The same number"; the night, whose second phrase follows the last word.
- tools/mix.py lays all this by the times the storyboards give. The score goes down 7 dB under words, slowly; what lies under a whole scene stands still (3 dB). My first mix let the rain and the pen jump up in each short pause: that was the old "gusts" once more. Each spark lies on a stroke that is seen.
- tools/mixfar runs it on palladion-eng6 and brings back parts to listen to. A sound's time comes from the storyboard, so: words or sounds moved -> boards -> mix -> draw.
- Three takes of the voice (100 credits): "It heats a hand held near it harder than the Sun ever will", "When it is hotter, the hump grows", "That makes no sense for a wave".
- The runner brings the whole out/ back each time: a 3 GB master left there makes every still wait half an hour. Move it away after it is fetched.
- The owner compared smooth motion between the paintings with the held drawings and prefers the held ones ("smooth is still awkward ... drawing feels comparably natural"). The figures stay as they are.
- The flood of blue light rises to the white and is cut off with the picture; the quench begins with the water, not with the steam; the sparks are torn out of the running coil's crackle.
- keep/film_v10.mp4, 1920x1080, 427.4 s, and the 4K master: -14.6 LUFS, highest peak -0.9 dB. All scenes pass --strict on the 52nd. Heard whole four times and in parts four times.
- The last listener's list, nothing of weight 3. Left as it is: the solo cello sounds sampled when it stands alone (6:13, 6:57), a listener before called it the best place; the clock is dry in a room without air (3:40); the sparks are dry and alike (they are recorded crackle, cut short; two makings of a whole coil sounded like an engine and like frying); the knife falls on the word "sodium" and the pencil dots on "every point" because the picture has them there; the voice is even all through, also in the flood of light; the cuts at 0:18 and 0:24 are hard in the picture and so in the sound.
- Next, if the sound is taken up again: air and a room for the clock, the sparks and the dots; real players for the cello.

## Last pass (v11, 2026-12-28)

- The mug has one place, the room's. `tools/art5.py` takes the one at the doorpost out of the kneeling drawings, and lets the room's mug be seen where her hair no longer covers it. `tools/art1.py` no longer puts the other one in.
- The bench in the kneeling drawings stays the painter's. The room's own bench is shorter, with a bright end, and would jump more.
- The plunge is a new take (`hands.wav`): two hands into water, no bucket struck.
- The quench is a new take (`quench2.wav`): one sizzle that dies away.
- The forge bed is three stretches at once, each evened (`even()` in `tools/mix.py`), so no tick stands out.
- Each spark is built by itself: a tear of the running coil, long or short, with a little of a spark from a real hall, and the hall's tail (`hall()`). The clock and the pencil have a small room.
- The roar's last swell is 2.5 dB lower and rises less.
- The film ends on 2.5 s more of black. The last chord, the crickets and the embers go down to nothing in it.
- Looked at and kept: "The same number: h" beside 6.55 and 6.57.
- Drawn on the GPU machine: 1080p (968 MB) and the 4K master (3.0 GB), 429.9 s, -14.6 LUFS, peak -0.9 dB, the last second is digital silence. They are in ../finished, with the .vtt; the older videos are deleted. Sources: keep/v11_source (keep/v10_source/art is what `tools/art5.py` reads).
- Left as it is: the second spark at 4:25.8 falls inside a spark that still burns; the clock is cut with the picture at 3:49.
