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

**Authors' shaders where a ray lands** (built 2026-12-27, for the 53rd; agreed with `C12-package-shaders`). What a material written as a shader answers there is said on its page (`2026-12-25-materials-exactly.md`): asked as from the camera, with `v` back along the ray, a pixel as wide as at the length of the whole path, `...X` and `...Y` a 1,024th of it; `lightOnly` and its opacity count as answered.
- *The primitive is places that somebody writes, answered by the authors' kernels:* `materials::Asked` (`cpp/render/materials/asked.h`, `shaders/view3d/asked.slang`), for whoever has places to ask about. All the light first; the mirrored rays next, which show such a thing in its plain colour today; `C12-package-shaders`' further points inside a pixel; the measured fill in the place of its interpreter; clear solids.
- *A written place* is `writeMaterialPoint`'s words and nine more: the way that it is met along, how wide a pixel is there and how its two sides lie (the camera's own for what the eye sees straight, across the way for the rest), and what they are in the thing's own space, by where the thing stands then: a copy, or one that turns while the shutter is open, has another place than its look. `MaterialView::through` says that a view's points are such, so it is one uniform branch in the kernel round an author's code and no second module in a package (which has to be built again: the kernel's name says so).
- *In waves.* A slot belongs to one thread, which follows its pixel's samples one after another as ever. When a path meets a surface that wears a shader, the thread keeps all that it was at in its slot (256 bytes), writes the place, puts the slot on that shader's list, and ends. The authors' kernels go over the lists, a record of 16 bytes a slot; the next wave takes up those that asked. A pixel's samples are summed in their order by its own thread, so the order in which the card puts slots on the lists changes no byte. A frame without such a surface keeps its one dispatch and its bytes.
- *How many waves:* 64 in a round, each sized by the GPU, so an empty one costs its barriers. A round is of 16,384 places of 64 pixels (a million slots, some 400 MB), 1080p has three; a thread follows 8 samples, a node about 4 million. **What it leaves out:** in the last wave such a surface is of the plain colour that is stated beside its shader, for the paths that are still on their way.
- *A shader that is dear* is cut in slabs, as a view's are, each within the bound on a dispatch.
- **What it leaves out in shadows:** a surface whose shader can let light through throws no lamp's shadow, as in a plain frame (the SDK says so of `ShaderMaterial`); only the light that goes from thing to thing is held up by it. To lift it, a path on its way to a lamp asks too: what the lamp would bring is kept in the slot, and each such surface on the way takes its share by its answer. For foliage and cloth cut out by a picture, after the 53rd.
- *Not yet:* a painted surface (`IPaintedSurface`), which is to be a matte one of its own `BaseColor` where a path meets it and to be told what arrives at the eye's own points; copies that give their shader numbers of their own. Both are refused by name.

**A video with all the light** (built 2026-12-27; `palladion master --light all`, `--light all` or `all:CODES` of a scene's and a film's own command). Each frame is made until it is good enough, as a picture is, and the encoders and how chunks are named are every other video's.
- *The sums have a job of their own beside the encoder's.* A hardware encoder's sink has one surface for each position of its stream and none for a sum. So one job makes each frame's sums, and as a frame's last one is in the store, the encoder's stream is told of one position more, which only shows it (`SummedSource`). The lossless sink reads bytes, and takes the sums' own stream.
- *A chunk is named by how good it is to be*, as a picture is; the sums are not, so a better one goes on from where another ended.
- *A chunk is a second long at most*, and half as much again where a stretch ends, against eight of an ordinary video (`media::CutRule`). A frame takes seconds, so an edit of one frame draws at most that much again and not 480 frames, a stop loses no more, and several cards can make the chunks of one film.
- *Not yet:* films with passages between their shots, which are refused by name.
- It is slow and right: what a film with all its light looks like, and what each faster way is judged by.

**A denoiser on each frame by itself makes stills and no film** (tried 2026-12-27; five scenes, 960x540, 8 frames over .4 s, against 16,384 samples). Open Image Denoise takes away as much pixel grain as 4 to 16 times the samples do. What is off over places of 24 pixels, and how that swings from frame to frame, stays: 1 to 2 times at 64 samples, and nothing from 256 on. Codes of 255, a pixel / a place / its swing: `classroom` at 64 samples 10.5 / 1.77 / .48, denoised 3.1 / .71 / .36, with 1,024 samples 3.3 / .44 / .14; `gearbox` 3.8 / .45 / .08, 1.5 / .30 / .07, 1.2 / .17 / .03. To denoise the arriving light without the surface's colour is no better anywhere than the finished light with colour and normal beside it, and worse where things mirror. An edge-keeping filter of our own by the measured spread loses to it. So a denoiser belongs where light stands still between frames: at the keys of kept light.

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
- *A lamp's light on what a path meets after a matte surface* is taken as from a rougher surface: a lobe up to .35 wide for the first sample, narrowing as the sixth root of their number (Kaplanyan and Dachsbacher, 2013: such a width costs less than the grain it takes away, and goes to nothing). It is as much light, eye's way by eye's way, spread wider; a lamp as wide as that changes nothing. **Only as wide as what faces within the lobe is seen small from the place that is lit** (a tenth of a radian): on a tube or a ball that is a short piece, which looks the same, on a flat side it is all of it. The first form softened both alike, and `C9`'s exact picture showed what that did: a polished box throws a bright patch on the floor beside it, which was up to 29 codes too dark after 1,024 samples (the table below). **What it leaves out:** how sharp the bright shapes are that bent, polished things throw on what stands about them, along a tube too, which is bent one way alone: where such a tube ends, or a shadow crosses it, its light on the floor ends softer than it should (a lobe widened one way only would lift that). What the eye sees itself, straight or in a mirror, is exact.

| 480x270, 1,024 samples a pixel, off in root of the mean square (of cells of 6x6 pixels, which is what isn't grain) | nothing softened | all alike, as first built | by how bent it is |
|---|---|---|---|
| a polished box, a ball and a ring on a floor, against `C9`'s exact picture of all the light | .74 (.16) | 2.53 (2.39) | .74 (.16) |
| `C9`'s desk with its finish, against the exact picture | .74 (.27) | .74 (.27) | .74 (.27) |
| `classroom` 300, against 16,384 samples with nothing softened | 4.72 (1.18) | 3.96 (1.05) | 4.26 (.98) |
| `gearbox` 300, likewise | 1.27 (.22) | 1.20 (.35) | 1.26 (.23) |
| `diorama` 300, likewise | .73 (.13) | .71 (.14) | .73 (.13) |

What came with both rules, before softening went by how bent a thing is:

| 960x540, 4,096 samples a pixel | `classroom` | `gearbox` | `diorama` |
|---|---|---|---|
| Grain in all, as stated: neither | 3.56 | .81 | .72 |
| guided | 2.64 | .75 | .52 |
| guided, and lamps softened | 1.95 | .69 | .50 |
| Fewer samples for the same grain, with both | 3.3 times | 1.4 times | 2.1 times |
| Places of 32x32 pixels against 16,384 guided samples: guided, root of the mean square (worst) | .15 (.8) | .02 (.1) | .04 (.3) |
| with lamps softened | .44 (2.6) | .16 (1.2) | .08 (.5) |

A sample takes about as long as before. **In scenes the rules weren't made on**, 1,024 samples, guided against not (both with lamps softened): `lantern-film` .99 against 1.77 codes, 3.2 times fewer samples; `wall-film` .19 against .31, 2.5 times; `expr_surface`, one thing under the open sky, .12 both ways; `hub_gear` and `saddle` had no such pair drawn. Guiding loses where its cells mix things that are lit otherwise, and nothing worse than the share of a fifth that never goes by it was seen.

**When the guide is trusted, and what a picture lacks on its way.** In the closed white room each path brings just the sky's light where it goes unguided, so all that is missing there is the rules' own doing. After 1,024 samples it lacked 3.5 % of its light, after 4,096 1.2 %, after 16,384 .4 %: a guide that knows little gives most paths a little less than what is right and few of them many times it, and the few are seldom met. It is trusted by half once a cell has heard of 4,096 ways, where it was 64: then 1.3 % and .6 % are missing, and `classroom`, `gearbox` and `lantern-film` have the same grain for as many samples. With 16,384 `lantern-film` had 5 % more. About .5 % after 1,024 samples and .3 % after 4,096 come from another thing, which stays: samples go where grain is seen, and a place that has not met its bright paths yet seems good and gets fewer. It goes to nothing as samples grow, and is under a tenth of the grain that is stated.

**A surface that sends back more than comes to it** (a base colour above 1): light that goes between two such would grow without end. `reading_room` has colours of 60 under lamps a sixtieth as bright, to hide a gloss, and came out white. So the eye sees such a surface as its author has it, and what it sends on to other things is held at all that comes; who asked for the picture is told which surfaces these are (`LIGHT_HELD`). **What it leaves out:** the light that a film's author meant such a surface to throw on others.

A width of .5 took away more grain (1.71 in `classroom`) and moved places by up to 4.5 codes; .25 took away less (2.31) and moved them by 1.1. To soften everything that such a path mirrors instead of lamps' light alone gained nothing and moved more. Tried and dropped: rays from the lamps that leave a list of lit polished places for paths to look at (8 looks at each surface): a tenth fewer samples at twice the time.

**Slices**
1. *Done.* The two kinds and their kernel on Vulkan; a program that draws a package's frame (`pld-traced-frames`); `classroom` against `C9`: over 43,200 pixels, 480x270 and 16,384 samples, squares of 8x8 pixels differ by .64 codes rms, 1.96 at the 99th percentile and 2.57 at most; the mean by .54, of which `C9` states .33 as its own look's.
2. *Done.* Each sum by itself: the same bytes in one work or in parts, at every window tried, on a poisoned store, with an edit in between, stopped and gone on from (`TracedFrames.TheSameBytesHoweverASumIsMade`; the loop's rules in `trace_test.cpp`, `*Sum*`). That holds within a process. Between processes `classroom` at 1080p, drawn 25 times on an L40S beside others, had one code of difference in 1 to 3 of its two million pixels in 11 of them, and once in ten on an L4: always the same few pixels and the same two values, and some far apart always together. So a structure for rays seems not to be built bit for bit the same twice by the driver (not proven). Asking again where a ray goes through an edge changed nothing. A part's length on an L4 below.
3. The shutter, a camera that moves; `gearbox`, `diorama`: *drawn and looked at*; a moving label over them without blur alone (see what is refused); the pictures go to the owner through Palladion-advisor.
4. From the command line: *pictures and films done* (`frame`, `sheet`, `storyboard`, `keys`, `chunks`, `master`; 8 and 10 bits), a film's chunks a second long. Metal after `c5/lit-metal-sky`.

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

**A film's frames, where surfaces wear shaders** (2026-12-27, 1920x1080, one step of the shutter, 3 codes asked for; films of the wide and unseen sets that nothing here was tuned on). A frame is a chain of 40 to 160 sums, and each sum has a position of its own in the stream, so a processor described, lowered, checked, printed and hashed the whole chain again for every one of them. Three changes took that away: nodes of one shape are lowered once in a plan; a plan takes the fragments of the one before it, and a job's sources of sums share one memo with room for so many nodes, so the next frame finds each plan made; and a sum in which shaders are asked has 8 million samples, not 4.

| Seconds a frame | before | nodes of one shape once | all three | samples a pixel |
|---|---|---|---|---|
| music, 420 to 423 | 43.6 | 9.3 | 12.4 on an L4 beside others, 6.8 on an L40S | 239 |
| container_port, 420 to 423 | 15.7 | 9.3 | 8.4 on an L4 beside others | 156 |
| drawn_and_strange, 240 to 243 | 29.7 | 15.0 | 12.8 on an L4 beside others | 197 |
| music, five frames over its length | | 31.3 | 26.5 on an L4 beside others, 17.3 on an L40S | 255 to 627 |

L4 at 1.3 to 1.8 GHz and 56 to 70 W, L40S at 2.4 GHz and 212 W; the same bytes on both. The time doesn't grow along the chain any more (it had: 70 ms for the 20th sum, 250 ms for the 250th). On an L4 the card is now what a frame waits for; on an L40S it still is the processor, some 100 ms from what a sum tells to the next one's work. *What would take that away:* a third sum on its way, or a description that is kept between a frame's sums.

**Daylight.** Where suns stand beside an automatic fill alone, the page gives the scene an even light from far off (`3d-light-definition`, "Daylight"). With all the light it is an environment: the frame's description has it as a sky of one colour, which no camera sees and metal mirrors. Until 2026-12-27 it was left out, and steel in `plate` was black.

**Seen in stills of scenes that weren't tuned on**: `plate`'s sand shows single grains, since a shader's pattern is asked at a sample's width and not at a pixel's; `music`'s strings throw their shadows on the felt and the hammers stand in the lacquer, and the teal and green that the ordinary light's stand-ins leave there are gone.

**What an author says of a scene's light holds in all the light** (agreed with `C9`, the exact renderer and the lit page, 2026-12-28). `fill_light=k` multiplies once what a surface sends on to a matte place; lamps, glow, the sky seen straight and what a mirror shows are not scaled, and a package that says nothing has 1. A sky always has its shadows. Things with `casts_shadows=False`, things that keep their own colours, and cards keep neither a lamp's nor the sky's light off. `lights_others` counts on every surface. Things under a shutter leave the light of every moment they stand in (up to eight a frame), changing shapes included.

**How true the stated error is** (2026-12-28, 960x540, pictures without screen effects, against 8,192 samples of the same place; an L4 beside others). "Off" is the line that one place in a thousand passes, and beside it the whole picture's:

| | asked for | stated | off | whole | samples |
|---|---|---|---|---|---|
| container_port 700 | 3 codes | 2.7 | 3.5 | 2.3 | 369 |
| drawn_and_strange 200 | 3 codes | 3.0 | 3.8 | 1.9 | 418 |
| music 157 | 3 codes | 3.1 | 3.5 | 1.9 | 870 |
| music 250 | 3 codes | 3.1 | 3.8 | 2.0 | 850 |
| music 400 | 3 codes | 3.7 | 3.4 | 1.5 | 296 |
| the same five | 64 samples | 5.9 to 13.5 | 6.3 to 13.7 | 2.2 to 5.7 | 80 to 96 |

So a stated error is 10 to 25 % too low where few samples settle a picture, and never far off. *Tried and dropped:* telling the error from two rows of samples that know nothing of one another. It said the same (2.8 to 3.1), took 7 to 13 % more samples for it, and at equal samples was no nearer to the truth, since each row alone lies less evenly than both together.

**Where the samples go** (share of all samples by what is still uncertain; the same films; `c12/where-samples-go`):

| | music 157 / 250 / 400 | drawn_and_strange 20 / 200 | container_port 700 |
|---|---|---|---|
| what the first surface mirrors | 66 / 26 / 42 % | 5 / 5 % | 17 % |
| lamps on the first surface | 16 / 68 / 40 % | 14 / 23 % | 2 % |
| lamps' light sent on once to a matte place | 11 / 4 / 11 % | 7 / 10 % | 6 % |
| sky and glow on a matte place | 1 / 0 / 3 % | 19 / 18 % | 45 % |
| what comes to a matte place from further off | 4 / 1 / 1 % | 48 / 41 % | 28 % |
| thrown on by a mirror | 4 / 1 / 3 % | 7 / 4 % | 2 % |

Two things take most of it, and they are different ones: scenes of polished things pay for mirrored lamps and mirrored things, outdoor and matte scenes for light that is sent on. The first asks for lamps' mirrored light in closed form with few mirrored rays, the second for light that is worked out at a film's keys and read by its frames. Both are needed; neither alone shortens every film.

**Quiet lamps and thin highlights** (2026-12-28, `c12/quiet-lamps`). *What a lamp brings* is weighed over sixteen ways to it, half to places on the lamp and half as the surface sends light, and one of them, each as likely as what it brings, is asked what is in it. Ways on look for no lamp any more. The picture is the same (8,192 samples each, five frames of three films: means within .005 codes, places within the two pictures' own chance), and at 3 codes music needs half the samples (850 → 513, 870 → 435, 296 → 185 a pixel), the rabbit and the port as many as before. *A highlight thinner than a quarter of a pixel* is held to white before it is averaged with the dark beside it, as the page has it (I4): a quarter's samples on such places are summed apart, told by the light that no chance is in, and the quarter is shown as the mean of the two parts' looks. Music's strings at 480x270 against the exact picture: 12.7 codes RMS before, 3.6 after. What is held is a glint of a *place*. A pane, which a sample meets or passes by chance, is at the same places as what is behind it: what is seen through something see-through is never held (C9 found the gearbox's pane without the lamp that it mirrors). And what reaches a place while the shutter is open is averaged as light first, so a highlight that passes over it is a streak: a sample that has met a glint looks at its place at another moment, and is one of a glint if there is one as well. The stated error goes by the same: the two parts' own chance, and that of how many samples fall on each. A thin bright line that is seen in a mirror, or through a pane, is still averaged first. The glow round a picture's highlights reads what is shown, so it gets less light from such a line than it did.

**What is left, and what was tried for a tenth of the time** (2026-12-28 and 29). With lamps quiet the error still falls with the root of the samples. Of a sample's variance 36, 6 and 22 % in music's three frames, 19 % in the rabbit and none in the port lie in the place itself; the rest is chance of what follows. So no better way to draw samples alone reaches ten times, and neighbours were asked to share what arrives: the lamps' shadows, the light that comes to a matte surface and the light it mirrors, each as a ratio to what is known without chance of a surface, over a neighbourhood of up to 62 pixels that knows place, normal and roughness and stops where the ratio differs by more than chance. All of it offline, on sums told whole. The figures, how they were checked and what was dropped: [the ledger](../ledgers/2026-12-28-3d-path-sample-budget.md) (branch `scratch/light-fine` until it lands).

| 1080p on an L4, 3 codes in the mean over places of 8 x 8 | paths today | shared | seconds today | shared |
|---|---|---|---|---|
| container_port 700 | 181 | 20 | 6.2 | .6 |
| music 157 / 250 / 400 | 250 / 301 / 83 | 98 / 175 / 49 | 7.8 / 9.9 / 2.5 | 3.0 / 5.6 / 1.4 |
| drawn_and_strange 200 | 174 | 145 | 8.6 | 7.1 |

(A path a pixel costs 25 ms a frame in music, 29 in the port, 42 in the rabbit. The passes that share aren't in the times; some 50 ms, a guess.) Four frames in a row don't pump: the mean error of a place changes less from frame to frame than unshared at the same paths.

*What decided against more:* cheap looks at the first surface would help the piano only if they were hundreds. With its base known exactly music 250 needs 48 paths, with 64 real looks 170: where in a pixel, and when in the shutter, a thin bright string is met is the chance, and 64 looks don't settle it. Sharing by the surface that is seen in a mirror brings nothing over sharing along the mirror. Two ways on from one look need 1.6 times the paths for a fifth less time a path. In fur even a fit of the exact light over 7 x 7 pixels, told the normal, the depth in the coat, the lamps' shadow and the hair's colour, is off by 3 codes.

**Next, once the owner ends the pause.** The order is new since 31 December, after the owner's rulings of that day (root spec, "Subsystems", track 3; what they mean for the 3D picture: the end of section 10 of [its design](../specs/2026-12-24-c12-3d-picture-design.md)). The tracer waits for no other track.
1. *One executor for NVIDIA cards, chosen by a comparison.* Three forms of one tracer: today's (ray queries in compute kernels), Vulkan's ray-tracing pipelines with reordering, and CUDA/OptiX. One is then kept as the main one.
   - The estimator is the same in all three, lamps by weighed ways and sharing between neighbours included, or it is the estimator that gets measured. Sharing takes most of a frame's rays away (the port from 6.2 to .6 s by the offline study), so what is won by faster rays differs with it and without it: both are measured, with rays, shading, sharing, hand-over and the building of structures timed apart.
   - The same card, the time to the same error against the exact picture. And the memory each takes: OptiX builds structures of its own next to Vulkan's, and the scene reaches it by an exporter made for the comparison and thrown away after it ([map of crossings](../specs/2026-12-14-crossings-map.md)). The L4 and the L40S both have reordering. Among the scenes: the piano, the port, fur, one with authors' shaders on most of what is seen, one with much motion blur, and one that doesn't fit the card's memory.
   - *Film scale is in the design from the first day:* geometry and copies in a film's numbers, displacement by clusters, textures paged in with the same bytes each time.
   - Same bytes twice on one host may be given up by presets that say so, where it costs speed or quality; the exact ones keep it. A Mac draws for work and preview, and no parity is asked of it.
2. *The light of a thin thing over its whole width*, which the ordinary light reads as well: strings here, wires, spokes and bevels there. It is what looks don't settle (music 250 at 480x270 is 13 codes too bright in blue on its strings, 1.6 at 1080p). It holds for any ray that meets the thing, in a mirror and through a pane too, and not for the camera's pixel alone.
3. *Light kept in a body's cells*, read by both too: fur, leaves, as the coat of strands (`c12/fine-things`) keeps its lamps' shade. This and 2 are plain functions of a hit and its footprint, with the ray and the filtered read handed in: `rayQuery` and `SampleGrad` don't compile for CUDA with the pinned Slang.
4. *Sharing as an option by its own name* for scenes that are mostly matte, never standing in for `--light all`, once 1 has its kernels: the unbiased picture beside it, its stated error by samples that the fit hasn't seen, places where that doesn't come down left unshared, judged first on sign_street with shadows and the desk's coloured shadows (C9's conditions). Weights compare small patches of a ratio less their chance; angle by roughness for what is mirrored, wide angles and a thick coat for matte light.
5. *Light and mist in the air.* Of 43 wide and unseen films 32 draw under all the light (29 December, four frames of each looked at). Of the 11 that are refused, each by name, six wait for this: wide/2 astronomy, chemistry, drawn_and_strange, life_and_the_body, medicine and music. The others: drawings on cards in the world (unseen/1 cats, hub_gear, kirchhoff), a sky picture that is seen (wide/2 buildings_and_cities), copies that give their shader numbers of their own (wide/2 animals_and_people).

*Done, and to be joined with `main`:* `c12/more-moments` (#1249): what crosses the picture while the shutter is open is a streak and not eight copies. Right to look at. The frame it is for, 170 of the strange film, takes 59.9 s where it took 40.9 on the same L4: 1.24 times the samples, each 1.18 times as long. What that .18 is isn't known; it isn't the processor's description of a sum. It conflicts with clear solids in six files.

*Smaller faults and gains, for when their place is open:*
- A thin dark thing before something much brighter than white is up to 45 codes too bright in single pixels (C9, `reading_room` 1560 at 480x270: 1.77 codes RMS over the picture, 768 pixels off by more than 12): window bars before the moon, a lamp's stem over the lit table, the brass rail. Drawn at 1080p and averaged in light those pixels go from 13.9 to 4.4 RMS. A quarter of a pixel is averaged before the look is taken of it, and only samples on places that are marked as brighter than white (`kGlints`) are held to white first. Find first why these aren't marked. By the code there are two ways to miss it: what is seen through something see-through never is (the moon, if a pane is before it), and light that comes by other things doesn't count (the table). Not checked yet.
- The lit front of a thing that passes fast is 2 codes dark (turning_metal 17).
- Lamps in closed form as the base: with `c5/surface-layers` they agree with the weighed ones within .3 to 1.2 codes in the mean over places.
- Fewer, larger sums a frame: a sum costs the processor some 100 ms on an L40S.

## Step two: the study's form on the same kernels

Four mirrored rays a pixel in one sharp view, lamps in closed form, matte light kept in cells and key views, a denoiser: a third of a second a frame at 1080p on an L4 for polished metal, by the study's own kernels.

- **What of the one view is read as it is:** its surfaces (`engine.surfaces` of the shutter's middle, `c12/one-view`), the next surface behind each pixel's nearest, and its margin. The light goes out in `engine.lit3d.wide`'s form over those surfaces. The shutter's lookup and `engine.lens` (`c12/lens`) then read it like any lit view, and motion blur and the lens cost this step nothing. What is new to them is one picture more, what is mirrored apart from the rest, with where it stands; and the lamps' mirrored part by quarters of a pixel. Both are agreed with C12-lens-3d before they are built.
- *To be looked at again with the comparison above* (31 December): two reasons for the choice below, that it runs on Metal and needs no hand-over to CUDA, count for less since the owner's rulings.
- **The denoiser: Intel's network with its published weights (Apache 2.0), run by kernels of our own.** The same bytes twice on one host then hold as for every kernel here, it runs on Metal too, it needs no second allocator and no hand-over between CUDA and Vulkan in the middle of a frame, and the weights are bytes in the lockfile. Intel's library stays the judge of our kernels, and is the way out if they can't come near its time: 39 to 117 ms a frame for three pictures at 1080p on an L4. The card's matrix instructions are tried first, on one plain layer of the network beside Intel's library on an L4, since they decide the time; under a third of its speed, the way out is chosen before the whole network is ported. Its next, smaller network is taken when it is released.
- **It closes** when the clock and the kitchen reach the study's scores (7.86 / 4.85 and 9.12 / 7.94 whole / worst place) and time, and three scenes that weren't tuned on theirs.

## Later, with what it should bring
- The sum kept on disk, so that a crash costs minutes and no hours: with `C12`'s store.
