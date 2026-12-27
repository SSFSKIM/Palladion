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
