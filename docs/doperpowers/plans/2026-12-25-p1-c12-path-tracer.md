# The path tracer in the engine: thin and right first, then a third of a second a frame

> Leaf plan of `C12` ([below-package design](../specs/2026-12-11-below-package-design.md), 4.13; `B12`, `B14`). Led by `C12-film-light`. Asked for by the owner (2026-12-25), cut in two steps by Palladion-advisor, agreed by palladion-e4. What is known of speed and picture is in [study 11](../ledgers/2026-12-25-film-light-study.md). Status: step one runs from the command line for pictures (2026-12-26), for the 52nd.

**What for.** All the light, followed to its end, drawn from an ordinary package. It proves the core on frames of seconds and minutes before the interfaces are published, it is the engine's highest level of light, and what is learned from it becomes the fast form.

## Step one: slow and right

**What has to be true**
- `classroom` 300 agrees with `C9`'s exact picture of all the light (`--light all --look-at place`, 480x270) within the errors that both state. That scene closes the step: a room, most of whose light is thrown back. `gearbox` and `diorama` 300 are drawn the same way and not tuned on.
- A frame of several seconds goes to the card in submissions of 0.1 to 0.25 s, no dispatch longer than one of them. Stopped, asked for again, and with an edit drawn in between, it gives the same bytes. An edit waits for one submission at most.
- The picture states its own error, and ends by it (below, "How many samples").
- A label over it, a moving one and a moving camera under the shutter are looked at, and the pictures go to the owner (design, section 9, 6a).
- Nothing in the package is made for it. What it can't draw yet it refuses by name.

**The form**
- *Two kinds.* `engine.light_sum` holds, for each quarter of a pixel, the light found so far, how much of the quarter shows light at all, what is shown as written; for each pixel the squares of its samples' brightness; and for each place of 8x8 pixels how many samples it has and by how much it is off. Its one input of its own kind is the sum before it, whose places say where its samples go. It is data, and shared. `engine.traced3d` makes the 3D view's product of the last sum, in the form the composite reads today (`y10.v2`, a quarter a sample), so labels, look, output and the overlay's steps are what they are.
- *A partial frame is a product:* the key of a sum ends in how many came before it. How good the picture is to be is in no sum's key, so a better one goes on from where that ended.
- *A sample* stands for a quarter, a moment of the shutter and, once the lens is on `main`, a place on it. Its numbers come from the view's hash, the pixel and the sample's index, so a still stretch is one picture and no kernel is told a frame's number.
- *What a ray meets* is `metAt`'s (`shaders/view3d/met.slang`, cut from the mirrored rays by 3d-light): the raster's own looks, places, images and holes, made into `lamps.slang`'s `Scattering`. That record is `B14`'s description of scattering; the mirrored rays, the measured fill and the path tracer read the one function. A package's shader at a hit is added there.
- *Transport:* at each surface one lamp by what it brings and one way along matte or mirrored light, each weighed against the other; what is see-through is passed by chance; a path ends by chance once it carries little. So the mean is right and only noise is left. No fill, no share of a sky sent on; a stated fill is left out and said, as `C9` does.
- *The numbers* are Sobol's first two dimensions scrambled in Owen's way, a pair for each choice of a path (`shaders/common/palladion/even_numbers.slang`): right in the mean after every sample, and nearer than chance.
- *Bounds:* a node adds about 16 million samples, whatever the picture's size: 60 to 130 ms of an L4, which is what an edit waits for. It has four dispatches with no barrier between them.
- *One thread, one pixel, many paths:* as one path ends the next begins, so threads side by side don't wait for the longest path of each sample. A thread follows 32 samples at most. A place that gets more is cut in pieces, each a group's, summed by themselves and added in order: the last places to be good are few, and without this most of the card had nothing to do.

**What the core didn't do** (read from the code, 2026-12-25; this is what the step was meant to find)
- *One frame's units are one submission.* A chain of sums in one graph goes out as one submission of seconds. No edit gets in between, nothing in it can be kept before its end, so a stop loses all, and past 20 s the watchdog ends the daemon.
- *All products of an attempt are held together*, 5 to 8 GB for a long chain.
- The daemon runs one device job at a time beside a video, and no client can stop a running one.

**How it is cured: a part of a frame is a position of its own.** A source (`source::SumsSource`) gives each sum of a frame a position in the job's stream; it goes on from the sum that the position before left in the store and leaves its own. Only the last position of a frame has a picture to give. The loop has five rules for it, none of which names light:
- a product whose form is `for_later` is stored though nobody in its own graph's end wants it (`graph::Form`);
- within a chain of them, the older ones make room first once a later one is stored and trusted, and the newest is let go last, when nothing else gives room;
- reading ahead pins no sum that a described position already goes on from;
- a source may ask which sum of a chain already stands (`Engine::standing`), so that a picture asked for again, or a better one, begins there;
- a node may have words for whoever asked for the frame (`graph::kToldPoint`): they are read back with it and come to the source as the position is committed (`JobSource::told`), and an open stream gets its next positions from them.

The loop's own next row, "What many frames read is made ahead of them, by work of its own", replaces the source's positions without a trace: graphs, keys and bytes are the same under both. The form with several graphs a frame (`M4`) is not needed for this.

**From the command line** as `palladion frame|sheet|render|storyboard|keys … --light all [--light-grain CODES] [--light-samples N]` (a grain of 2 codes where nothing is said). It is the frame loop's alone and has no stand-in: what can't be followed fails the job with `ALL_LIGHT_UNSUPPORTED` and names everything in the frame that stands in the way. Fills are left out. What was asked for is in the picture's key and in no product's. The reply says how far off the picture is and how many samples it took.

**What is refused, and what comes next** (2026-12-26). The wide set's twelve films, built on the 52nd's schema and asked for at frames 60, 200, 240 and 400: two are drawn. Ten are refused in every frame tried, all for one thing alone, *a surface with a shader of the package*. So that comes next (below); cards, text in the world and mist, which were to come first, stand in the way of none of those frames.

| Refused by name | Where it stands in the way |
|---|---|
| a surface with a shader of the package | 10 of the 12 films |
| light or mist in the air | `church_window`, `street_lamps` |
| lines on a surface | `ripple` |
| drawings or text on cards in the world; layers in the world | none of those tried |
| a sky that is a picture; a surface that changes its shape while the shutter is open; a lamp that stands in a thing beside more than 64 lamps | none of those tried |
| drawings that move over 3D that moves, while the shutter is open | labels that go with a moving camera, asked for with blur: one view stands under all of the overlay's steps, so a label's edge would show light of an instant when it wasn't there. It needs a sum for each step (a frame's memory times the steps, one chain after another), and comes with the film |
| clear solids that bend light | not in the schema yet: they come with `scratch/clear-solids`' form |

Copies that have a colour, a finish or a glow of their own are met with it, by the path tracer and the mirrored rays alike (`rays/met.h`, `met.slang`): the paper dragon of the wide set showed that both gave every copy the first one's.

**Authors' shaders where a ray lands** (planned 2026-12-26, for the 53rd; agreed with `C12-package-shaders`). What a material written as a shader answers there is said on its page (`2026-12-25-materials-exactly.md`, which comes with `c5/placed-light`): asked as from the camera, with `v` back along the ray, a pixel as wide as at the length of the whole path, `...X` and `...Y` a 1,024th of it; `lightOnly` and its opacity count as answered; a lamp's light is stopped by the surface's own opacity alone; a painted surface is a matte one of its own `BaseColor`, and at the eye's own points it is told `Arriving`.
- *The primitive is points that somebody writes, answered by the authors' kernels:* `materials::Asked`, for whoever has places to ask about. All the light first; the mirrored rays next, which show such a thing in its plain colour today; `C12-package-shaders`' further points inside a pixel; the measured fill in the place of its interpreter; clear solids.
- *A written point* is `writeMaterialPoint`'s words and two more: the way that it is seen along, with a bit that says the eye's own, and how wide a pixel is there, across that way. A word of `MaterialView` says that a view's points are such, so it is one uniform branch in the kernel round an author's code and no second module in a package. `completed` takes the way and the width from there; a word of the view says how many steps go to a pixel.
- *In waves.* A place in memory (a slot) belongs to one sample of the node, and holds all of its path between two waves: where it met the thing, which way it came, the triangle's normal and the point's, what it still carries, what it has found. One kernel follows each path through surfaces of the engine's until it ends or meets a shader; then it writes the point, puts its slot on that material's list and on the list of those that wait. The authors' kernels answer, a record a slot. The next wave takes up those that wait. At the end one kernel adds the slots to the pixels' sums in the samples' order. So the order in which the card puts slots on the lists changes no byte, and a frame without such a surface keeps its one dispatch and its bytes.
- *How many waves:* a fixed number in a node's passes, each sized by the GPU, so an empty one costs its barriers. What it leaves out is the light that has met more authors' surfaces than that: with 48 a hundred-thousandth where four fifths come back each time, half a hundredth in a room that is nine tenths white. To be measured: what an empty wave costs, and how the samples of a node trade against it.
- *A shader that is dear* is cut in slabs, as a view's are, each within the bound on a dispatch.
- *Judged by* the exact renderer's `materials` scene with all the light, by a scene where a shader answers just what an engine's surface has (the same picture, but for the record's rounding), and by the ten films of the wide set.

**How many samples** an author never states: a picture is made until it is good enough. (Built 2026-12-26, for the 53rd.)
- *The measure* is by how many of 255 codes a place of 8x8 pixels is off, as the picture shows it: the spread of each pixel's samples, as a step of brightness through the look and sRGB's curve, and the root of the mean square over the place. It is 0 where a pixel is fully lit or dark in any case. Samples that lie evenly are off by less than this says of samples at random, so nine tenths of it is what is stated.
- *How far that is true*, held against pictures of 12 to 230 thousand samples a pixel, 640x360: samples that lie evenly are off by .78 to .84 of what as many at random would be in `gearbox` and `diorama`, by .97 to .99 of it in `classroom`. So what is stated is about a tenth too much in the first two and a tenth too little in the third. Which it will be for a scene isn't known beforehand.
- *In scenes the number wasn't set on*, asked for 2 codes: at the line that one place in a thousand passes, `mathematics_in_space` was off by 2.0 and .8 where 1.4 and 1.5 were stated, `expr_surface` by 1.0 (1.0), `moving` by 2.4 (2.3). Their references state .5 themselves. A place is 64 pixels, so single ones lie to both sides of what is stated: up to 1.4 times it at that line.
- *Lone bright dots:* light that one path in many thousands finds stands as a dot of one pixel. A pixel whose light fewer than four of its samples brought is shown no brighter than the brightest beside it that isn't one (`traced_show.slang`); the sum keeps it. In `moving` the worst place went from 7.4 to 2.7 codes. It leaves out that light until more samples find it.
- *Where samples go:* to the places that are furthest off, each as many as bring it down to one level, the same for all, and as low as a node's samples reach (found exactly, by counting places). No place gets more at once than it had, and none less than a quarter of what a place beside it needs, which may have met what it has not yet. So a picture on its way is equally good everywhere.
- *When it ends:* when no place but one in a thousand is off by more than was asked for. The picture is the sum after the first that is so: two are always on their way, or the card would wait. The bytes hang on the sums alone, wherever a frame was stopped and whatever came between.
- *2 codes where nothing is said.* By eye, in a crop of `gearbox` at its own size, grain is barely found at 2.3 and plain at 5. A picture of a 2-code grain costs four times one of 4.
- *What it leaves out:* light that no sample has met yet is in no spread. Each place has 8 samples a pixel at least and a quarter of its neighbours', and that is all that guards against it.

**Fewer samples for the same picture** (built 2026-12-27, for the 53rd). In a room, one path's light varies far more than in a scene under the open sky, for two reasons found by letting light in at one step of a path alone. Most ways lead to dim walls and few to the window; and two thirds of `classroom`'s grain is the sun on the tubes of its chairs, thrown onto what stands about them.
- *Paths go where others found light.* The paths of a node tell what came along each way; the next node's go there more often. What is learned lies in cells of the world, a sixth of the picture's height wide at their distance, each with one of 54 ways to face and its half room cut in 64 parts that hold as much of the cosine each. A cell has no name: its number is scattered over 65,536 places, and two on one place learn together, so nothing hangs on the order in which the card finds them. All sums are whole numbers, so the same samples learn the same bytes. Four fifths of the ways that aren't mirrored go by it, by the root of the mean square of what came, and each way is weighed by how thickly both rules lay there, so the mean is right whatever was learned. What a cell sends on in all is known from whole paths too: one surface of each path hears at the path's end what came back to it. By single steps alone light got on by one thing in each node, and a closed white room with a small window (`TracedFrames.WhiteThingsInEvenLightAreNotSeen`) where 121 of 255 is right, had pixels from 89 to 157 after 4,096 samples; with it they lie from 113 to 147. It takes 78 MB a sum. The general primitive is *a table of what the world sends, by place and facing, that samples fill and later ones read*: a film's next frame, mist and the first guess of a denoiser can read the same one.
- *A path ends by what is still to be found*, as its cell knows it, against what its first surface sends on, and before its next way is chosen. To end by what it carries undid the guiding: a way that is taken often, since much light comes along it, carries as much less.
- *A lamp's light on what a path meets after a matte surface* is taken as from a rougher surface: a lobe at least .35 wide for the first sample, narrowing as the sixth root of their number (Kaplanyan and Dachsbacher, 2013: such a width costs less than the grain it takes away, and goes to nothing). It is as much light, eye's way by eye's way, spread wider; a lamp as wide as that changes nothing. **What it leaves out:** how sharp the bright shapes are that polished things throw on what stands about them, and a part of the light in the narrow shade beside them. What the eye sees itself, straight or in a mirror, is exact.

| 960x540, 4,096 samples a pixel | `classroom` | `gearbox` | `diorama` |
|---|---|---|---|
| Grain in all, as stated: neither | 3.56 | .81 | .72 |
| guided | 2.64 | .75 | .52 |
| guided, and lamps softened | 1.95 | .69 | .50 |
| Fewer samples for the same grain, with both | 3.3 times | 1.4 times | 2.1 times |
| Places of 32x32 pixels against 16,384 guided samples: guided, root of the mean square (worst) | .15 (.8) | .02 (.1) | .04 (.3) |
| with lamps softened | .44 (2.6) | .16 (1.2) | .08 (.5) |

A sample takes about as long as before. **In scenes the rules weren't made on**, 1,024 samples, guided against not (both with lamps softened): `lantern-film` .99 against 1.77 codes, 3.2 times fewer samples; `wall-film` .19 against .31, 2.5 times; `expr_surface`, one thing under the open sky, .12 both ways; `hub_gear` and `saddle` had no such pair drawn. Guiding loses where its cells mix things that are lit otherwise, and nothing worse than the share of a fifth that never goes by it was seen.

A width of .5 took away more grain (1.71 in `classroom`) and moved places by up to 4.5 codes; .25 took away less (2.31) and moved them by 1.1. To soften everything that such a path mirrors instead of lamps' light alone gained nothing and moved more. Tried and dropped: rays from the lamps that leave a list of lit polished places for paths to look at (8 looks at each surface): a tenth fewer samples at twice the time.

**Slices**
1. *Done.* The two kinds and their kernel on Vulkan; a program that draws a package's frame (`pld-traced-frames`); `classroom` against `C9`: over 43,200 pixels, 480x270 and 16,384 samples, squares of 8x8 pixels differ by .64 codes rms, 1.96 at the 99th percentile and 2.57 at most; the mean by .54, of which `C9` states .33 as its own look's.
2. *Done.* Each sum by itself: the same bytes in one work or in parts, at every window tried, on a poisoned store, with an edit in between, stopped and gone on from (`TracedFrames.TheSameBytesHoweverASumIsMade`; the loop's rules in `trace_test.cpp`, `*Sum*`). That holds within a process. Between processes `classroom` at 1080p, drawn 25 times on an L40S beside others, had one code of difference in 1 to 3 of its two million pixels in 11 of them, and once in ten on an L4: always the same few pixels and the same two values, and some far apart always together. So a structure for rays seems not to be built bit for bit the same twice by the driver (not proven). Asking again where a ray goes through an edge changed nothing. A part's length on an L4 below.
3. The shutter, a camera that moves; `gearbox`, `diorama`: *drawn and looked at*; a moving label over them without blur alone (see what is refused); the pictures go to the owner through Palladion-advisor.
4. From the command line: *pictures done*. A film next: chunks, the runner's flags, `master`. Metal after `c5/lit-metal-sky`.

**Times of the form that states its error**, 1920x1080, one still, on an L4 alone (2026-12-26; clock and power are means while the card was busy; the scene's structures and the read-back are in the time, the pipelines were made before):

| | Codes asked for | Stated: at the worst, in all | Samples a pixel, in the mean | Seconds | Clock, power |
|---|---|---|---|---|---|
| gearbox | 4 | 4.0, 3.1 | 202 | 2.8 | 1,851 MHz, 67 W |
| | 2 | 2.1, 1.8 | 679 | 9.2 | 1,852 MHz, 71 W |
| diorama | 4 | 3.7, 2.3 | 299 | 1.9 | 1,653 MHz, 63 W |
| | 2 | 2.1, 1.4 | 1,003 | 6.4 | 1,629 MHz, 70 W |
| classroom | 4 | 4.2, 3.7 | 3,932 | 32 | 1,512 MHz, 72 W |
| | 2 | 2.0, 1.9 | 16,876 | 139 | 1,539 MHz, 72 W |

"At the worst" is the line that one place in a thousand passes. The same picture is the same bytes in both runs. A first picture on a machine whose shader cache is empty waits about 45 s more for the kernels.

**Times on an L4 of the form before it**, every pixel with as many samples (`palladion-l4`, alone under `~/locks/measure` with `mark.sh --guard`, 1920x1080, 1,024 samples a pixel, one still; clock and power are means while the card was busy; the scene's structures and the read-back are in the time):

| Sums a part | classroom | gearbox | diorama |
|---|---|---|---|
| 4 | 16.3 s (1,651 MHz, 70.5 W) | | |
| 8 | 14.7 s (1,566 MHz, 71.5 W) | 11.9 s (1,626 MHz, 72.1 W) | 8.5 s (1,658 MHz, 70.6 W) |
| **16** | 14.4 s (1,515 MHz, 71.6 W) | 11.3 s (1,578 MHz, 70.9 W) | 7.3 s (1,537 MHz, 69.2 W) |
| 32 | 14.2 s (1,535 MHz, 71.7 W) | 11.3 s (1,572 MHz, 71.5 W) | 7.2 s (1,482 MHz, 71.0 W) |
| 64 | 13.4 s (1,563 MHz, 71.1 W) | | |

A frame is 2,048 sums there, so one is 4 to 7 ms, and a part of 16 is 60 to 120 ms: that is what an edit waits for. It is what the engine takes.

## Step two: the study's form on the same kernels

Four mirrored rays a pixel in one sharp view, lamps in closed form, matte light kept in cells and key views, a denoiser: a third of a second a frame at 1080p on an L4 for polished metal, by the study's own kernels.

- **What of the one view is read as it is:** its surfaces (`engine.surfaces` of the shutter's middle, `c12/one-view`), the next surface behind each pixel's nearest, and its margin. The light goes out in `engine.lit3d.wide`'s form over those surfaces. The shutter's lookup and `engine.lens` (`c12/lens`) then read it like any lit view, and motion blur and the lens cost this step nothing. What is new to them is one picture more, what is mirrored apart from the rest, with where it stands; and the lamps' mirrored part by quarters of a pixel. Both are agreed with C12-lens-3d before they are built.
- **The denoiser: Intel's network with its published weights (Apache 2.0), run by kernels of our own.** The same bytes twice on one host then hold as for every kernel here, it runs on Metal too, it needs no second allocator and no hand-over between CUDA and Vulkan in the middle of a frame, and the weights are bytes in the lockfile. Intel's library stays the judge of our kernels, and is the way out if they can't come near its time: 39 to 117 ms a frame for three pictures at 1080p on an L4. The card's matrix instructions are tried first, on one plain layer of the network beside Intel's library on an L4, since they decide the time; under a third of its speed, the way out is chosen before the whole network is ported. Its next, smaller network is taken when it is released.
- **It closes** when the clock and the kitchen reach the study's scores (7.86 / 4.85 and 9.12 / 7.94 whole / worst place) and time, and three scenes that weren't tuned on theirs.

## Later, with what it should bring
- The sum kept on disk, so that a crash costs minutes and no hours: with `C12`'s store.
- Ray-tracing pipelines with reordering for incoherent paths: not measured here; a third less time in one report on an RTX 5090.
