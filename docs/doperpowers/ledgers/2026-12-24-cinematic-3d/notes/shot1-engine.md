# Shot 1, the storm, in Palladion itself: how near it comes, and what stood in the way

From C5-cinematic-3d, 2026-12-25. Minutes are from the clock where a wall stopped the work (1 to 6, 9, 11, 12, 14 to 16) and from memory for the small ones. Engine: "the 50th" (`c12/on-50th` 5eb2e90372). Script `src/shot1_engine.py`, its shaders `src/shot1_engine.slang`, the exporter `src/shot1_engine_data.py` (the sea's points, sails, ropes, spray and lamps are the target's own arrays; all light and every surface is said again for the engine). Begun 19:31Z, first picture that shows the storm 19:55Z (24 min), three frames near the target 20:52Z (81 min), two seconds in motion 21:24Z (113 min), a last round of the water's mirror 23:33Z.

**Look at** `frames/shot1-engine-pair.jpg` (frames 60, 140, 176; engine left, target right), `clips/shot1-engine.mp4` (frames 128 to 176, 1080p; made before the last round, its water a little duller than the stills'; no jump in it but the lightning at 171 to 173, which is meant).

**In one line:** at the size of a thumbnail the two can hardly be told apart. In the full frame the water betrays it: the target's black water has crisp broad glints of the sky, the engine's is a finer, duller grain.

## Does the storm move?
Yes, by a way the guide doesn't name. **`P.ParametricSurface` whose formula reads an `X.SampledTable` at a number made of its own `u` and `v`** is a mesh given anew for each frame. (On the build of the Earth shot this was refused, `EXPR_SAMPLED_IN_KERNEL`; the 50th takes it.) The table holds each point's place and speed; the formula answers `place + speed * (t - the frame's time)`, so the open shutter smears every crest along its own way: real motion blur from data. One surface for each frame, each `visible` while its frame lasts.

| | |
|---|---|
| Sea in the clip | 1500 x 1270 points a frame (3.8 M triangles), 6 numbers a point |
| What a frame costs in the package | 134 MB; 49 frames 6.7 GB, in two packages because of wall 9. The table keeps 64-bit numbers: 91 MB of those 134 |
| Build | 88 s for 25 frames, 90 s for 24, of which 20 s are the script |
| Drawing | 9 min 18 s and 11 min 22 s for the two halves: the first frame came after about 5 min of opening 3.4 GB, then about 10 s a frame, 3 processors, card shared with path tracers at 100 % |
| One still, warm (sea 2250 x 1900, 570 MB) | 6.3 to 6.7 s with the shutter open, .9 s with `--shutter-steps 1`, card shared at 100 %. So the eight steps cost nearly everything: the formula surface is made anew for each |
| Sails and ropes | a `P.Mesh` for each frame, shown in its turn: no blur of their own bending, but small |
| Exporting the sea from Blender | 5 to 8 s a frame |
| The target in Cycles | 39 to 50 s a frame at 192 samples on the same card |

What these numbers leave open: how fast the storm is on a card of its own. It was never free while this was made.

## The walls

| # | What I wanted to say | What answered | How I got past it | Lost | Whose |
|---|---|---|---|---|---|
| 1 | A sea of points given for each frame | The guide has no word for it; `P.Mesh` takes one set of points | the formula surface over a table, above. Bilinear by two rows of the table (12 reads a point), so that normals come out smooth | 14 min to find and prove | guide first (one paragraph and this example); then SDK: `P.Mesh(points=table)` with speeds |
| 2 | Foam, milky water, thinness as numbers at each point | `SURFACE_COLOR_INVALID: Mesh: vertex_colors= beside the material 'Water', which gives all of its look`; by the core's nodes `SHADER_INVALID: Mesh (node 3): its material reads a colour or a value of each vertex, which no surface brings to it yet`, though the shader module has `kReadsColor` and `kReadsValue` | a picture over the surface's own u, v | 5 min | renderer and SDK. The module should not offer what nothing brings |
| 3 | A surface in two parts wearing one picture | silent: a picture covers each surface's own 0 to 1, whatever `u_range`. The foam hung in the water like curtains, twice, stretched | a picture cut for each part | 12 min, found by eye | guide; `at.uv` in the ranges the author gave |
| 4 | A sea of 4.3 M cells | at most 4,194,240 points a step (read in the source before it could refuse me) | two parts; see 3 | 2 min | renderer |
| 5 | Light of the glow behind the wave, but no gloss of it on the water | every lamp shines on everything in both ways. At grazing angles the sun laid an even sheen over all water, at any roughness | the sun at 22 % of its strength; the painted sky mirrored by my own shader instead | 40 min with the looks, the dearest | renderer and SDK: `gloss=` (or `specular=`) on a lamp, and which things a lamp reaches |
| 6 | The painted sky seen in the water and lighting it | no word for a picture as sky in this build | a ball of 4 km with a shader, and the same picture read in the water's shader. **"The 51st" (`c5/sky-picture`) has `P.Scene(sky="x.hdr")`**: not tried here; it would replace the dome, the guessed even sky light and half of the water's shader | 10 min | SDK, on its way |
| 7 | Spray and driving mist | no thing that is thin and scatters light | the target's own way: 12 clear cards that face the camera, each with a picture that numpy adds up from about a million drops, light over cover | 10 min | renderer: `c12/densities` (fog, glow, cloud) is about it; `c12/n6-field` would let them change over time |
| 8 | Air between the ship and the wall of water | an effect after the picture knows no depth | haze by distance in every surface's own shader (`#define`s, because of 11) | 8 min | renderer: depth in `P.ShaderEffect`, or fog in the scene |
| 9 | 49 frames in one film | after 2 minutes of building: `ProtocolError: a resource of 6404152240 bytes is over 4 GiB` | two packages, joined as pictures | 6 min | SDK: say it before the build from the tables' sizes; tables in 32 or 16 bits, which alone would halve this film |
| 10 | Glow round the lantern and at the lightning | no bloom. What reaches an effect is the finished picture, about 0 to 1, though the module's comment promises "some tens of times brighter" | what is nearly white, blurred three times and added | 8 min | renderer: `c4/frame-output` is about it; and the comment |
| 11 | A block of numbers shared by five materials | `SHADER_SOURCE: Params' field "air" is a Air; a field is float, int, uint, bool, a vector or matrix of them, an array of those, a Tex2D, a Tex2DUint or a Sampler` | `#define AIR float3 air_eye; ...` in each | 3 min | SDK: a struct of one's own |
| 12 | Brighter | `node.exposure` grew darker: it is EV100, so more is less. One stop dark for two rounds | `-log2(1.2) - stops`. With it the engine's light is Cycles' own, lamp for lamp: that part was a pleasure | 5 min | SDK: `camera.exposure` in stops, up is brighter |
| 13 | A torn sail | a material can't cut holes | the torn cells left out of the mesh: ragged, no fringe | 3 min | renderer: a cut-off in the material |
| 14 | Normals from arrays | `SURFACE_MESH_INVALID: Surface(normals=...)[3789] is zero, and a normal has a direction...`: one point in 100,000 refuses the build, and the line it pointed at made three meshes; I mended the wrong one first | zero normals point up | 8 min | SDK: name the mesh by its key; take the triangle's normal there |
| 15 | A shader with `normalize` | `SHADER_SOURCE: "Skin" compares or clamps what is no number (NaN), which two devices answer differently; it comes from normalize of a vector of length 0 in line 40 (...)` | my own `unit()` | 5 min over both shots | nobody's: the best message of the day. It tries the shader over ranges, so it also finds what never happens |
| 16 | The engine on a machine without a checkout | `the shader compiler .../pld-shaderc ended before it was ready` (its libslang wasn't there); `a picture's file is read by ffmpeg, which is not on the path`; `cpp/ir/schema/version.toml` missing | copied one by one | 10 min | build: one folder that holds all it needs. After that, script, package and picture on the card's own machine: 40 to 60 s from a changed number to the storm, 5 s for a small scene |

My own mistakes, for the count: a race in my exporter (12 threads over one dictionary of the target's sea), 10 min; a mesh with a bevel by angle has other corners in each frame, so its triangles can't be kept, 5 min.

## What a viewer sees between the two, most seen first

| | In the engine | In the target | What would close it |
|---|---|---|---|
| 1 | Water between the foam: a fine, even, rather dull grain | black, with crisp flakes of sky on the slopes that face it, and the lantern's gold broken into short strokes | true mirrors: a ray, or the sky's picture filtered for the roughness (6), with the wave before it in the way. Mine reads the sky without asking what stands between |
| 2 | The lantern browns the whole slope below the ship | its gold stays in the glints, the water about them is black | its light on the water's body is Lambert's there, however dark the colour: gloss and body of a lamp apart (wall 5) |
| 3 | Ropes and thin masts are dotted | clean thin lines | more samples of an edge, or lines as wide as a pixel at least |
| 4 | The hull has small bright specks from the lantern | dark, soft | thin polished parts keep their gloss when they are smaller than a pixel: `spread` helps where I can say it; Poly Haven's normal pictures come in without it |
| 5 | Mist lies in flat sheets, a little even, and the ship of frame 60 is clearer than it should be | it thickens towards the trough and takes the lantern's colour | `c12/densities` |
| 6 | Lens: the near water is blurred by a filter that has its depth from my numbers | true circles of confusion, bright glints open into discs | `c4/frame-output`, or depth in an effect |
| 7 | The light through the crest is a colour by thickness, painted in the shader | the same trick in the target | nothing: here they are alike |

## Which would I build first for this shot
1. A mesh whose points come from a table by frame, with speeds, in 32 bits (walls 1, 9), and its triangles kept between the shutter's steps where only a shift differs: 6 s a frame would come near 1 s.
2. Lamps with "no gloss" and "only these things" (5).
3. The sky as a picture that lights, stands behind and is mirrored (6), with what stands in the way.
4. Depth in effects, and light before the look (8, 10).
5. A thin medium (7).

## Later the same day: the dense-shape work of `c12/n4-dense-shapes`
The same script, unchanged, on the head meant for the 52nd (00ef412581). It draws a dense shape that changes at two moments of the open shutter in place of eight, and finds the shape's bounds from its tables by blocks, where the processor used to read them whole.

**Look at** `clips/shot1-engine-52nd-beside.mp4` (last night's clip left, new right), `clips/shot1-engine-52nd.mp4`, `frames/shot1-engine-52nd-pair.jpg` (still 140), `frames/shot1-engine-52nd-strips-138-141.jpg` and `-170-173.jpg` (consecutive frames, old | eight moments | two | their difference times 8).

| L4, nothing else on the card, 1080p | Shutter open | One step |
|---|---|---|
| Still, sea 2250 x 1900: GPU a frame, warm | 253 ms | 130 ms |
| Still: from the call to the PNG, warm | 1.65 to 1.8 s (6.3 to 6.7 s last night, on a busy card) | 1.6 s |
| Still: the first picture of a cold engine | 6.8 s | |
| Clip, sea 1500 x 1270: GPU a frame, warm | 194 ms (241 ms at eight moments) | 99 ms |
| Card's memory at its highest | 14.8 GB the still, 13.4 GB the clip | 12.6 GB, 5.7 GB |

The package didn't change: 573 MB for the still, 3.4 + 3.1 GB for 48 frames. Of the 1.55 s the engine spends on a still, .9 s reads the package and .4 s the scene, again in each call; .3 to .4 s is the picture. The clip's two halves took 40 s and 25 s through the daemon on a shared L40S, opening the packages and writing the pictures included, still at eight moments (last night 9 min 18 s and 11 min 22 s).

**Two moments or eight:** not to be told apart in motion. The water moves 4 px a frame (median), 9 in the fastest tenth. What differs is the lantern's gold glints on the water below the ship: single ones sit a pixel aside or split in two; .7 to 1.4 % of the picture's pixels differ by more than 8 codes of 255. Spray, foam and crest: nothing. Frame 171, where the lightning begins inside the shutter, was 1.4 codes darker; mended on that branch after this. Small bright things faster than about 9 px a frame are not in this shot, so it doesn't test them.

**What costs now is light, not shape:** the lamps' shares take 136 of the still's 253 ms and the sky's light 44; the sea's shape 27.
