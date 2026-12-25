# The path tracer in the engine: thin and right first, then a third of a second a frame

> Leaf plan of `C12` ([below-package design](../specs/2026-12-11-below-package-design.md), 4.13; `B12`, `B14`). Led by `C12-film-light`. Asked for by the owner (2026-12-25), cut in two steps by Palladion-advisor, agreed by palladion-e4. What is known of speed and picture is in [study 11](../ledgers/2026-12-25-film-light-study.md). Status: step one started 2026-12-25, on the 51st's line with `c5/surface-light-52`.

**What for.** All the light, followed to its end, drawn from an ordinary package. It proves the core on frames of seconds and minutes before the interfaces are published, it is the engine's highest level of light, and what is learned from it becomes the fast form.

## Step one: slow and right

**What has to be true**
- `classroom` 300 agrees with `C9`'s exact picture of all the light (`--light all --look-at place`, 480x270) within the errors that both state. That scene closes the step: a room, most of whose light is thrown back. `gearbox` and `diorama` 300 are drawn the same way and not tuned on.
- A frame of several seconds goes to the card in submissions of 0.1 to 0.25 s, no dispatch longer than one of them. Stopped, asked for again, and with an edit drawn in between, it gives the same bytes. An edit waits for one submission at most.
- The picture states its own error.
- A label over it, a moving one and a moving camera under the shutter are looked at, and the pictures go to the owner (design, section 9, 6a).
- Nothing in the package is made for it. What it can't draw yet it refuses by name.

**The form**
- *Two kinds.* `engine.light_sum` holds, for each quarter of a pixel, the light found so far, how much of the quarter shows light at all, what is shown as written, and the squares of the parts' means. Its one input of its own kind is the sum before it; its parameters say which samples it adds. It is data, and shared. `engine.traced3d` makes the 3D view's product of the last sum, in the form the composite reads today (`y10.v2`, a quarter a sample), so labels, look, output and the overlay's steps are what they are.
- *A partial frame is a product:* the key of a sum ends in its range of samples. The total is in no key, so more samples go on from where fewer ended. How many samples a pixel has is in the product, which its readers divide by: a sum may some day pass by the pixels that are sure enough (below, "How many samples"), and no interface moves for it.
- *A sample* stands for a quarter, a moment of the shutter and, once the lens is on `main`, a place on it. Its numbers come from the view's hash, the pixel and the sample's index, so a still stretch is one picture and no kernel is told a frame's number.
- *What a ray meets* is `metAt`'s (`shaders/view3d/met.slang`, cut from the mirrored rays by 3d-light): the raster's own looks, places, images and holes, made into `lamps.slang`'s `Scattering`. That record is `B14`'s description of scattering; the mirrored rays, the measured fill and the path tracer read the one function. A package's shader at a hit is added there.
- *Transport:* at each surface one lamp by what it brings and one way along matte or mirrored light, each weighed against the other; what is see-through is passed by chance; a path ends by chance once it carries little. So the mean is right and only noise is left. No fill, no share of a sky sent on; a stated fill is left out and said, as `C9` does.
- *The numbers* are Sobol's first two dimensions scrambled in Owen's way, a pair for each choice of a path (`shaders/common/palladion/even_numbers.slang`): right in the mean after every sample, and nearer than chance.
- *Bounds:* a node's samples are counted in units, one for each pixel of a sixteenth of the rows, so one node of a 4K picture may add a part of a sample. Each node adds about a million samples in one dispatch, whatever the picture's size. That is the bound: Vulkan has none by default.

**What the core doesn't do yet** (read from the code, 2026-12-25; this is what the step was meant to find)
- *One frame's units are one submission.* A chain of sums in one graph would go out as one submission of seconds. No edit gets in between, nothing in it can be kept before its end, so a stop loses all, and past 20 s the watchdog ends the daemon.
- *All products of an attempt are held together*, 5 to 8 GB for a long chain.
- The daemon runs one device job at a time beside a video, and no client can stop a running one.

**How it is cured.** Each sum is made by an attempt of its own, which holds two sums and nothing else. That is the loop's own next row, "What many frames read is made ahead of them, by work of its own", with `InstanceContext::only` (`c12/n3-only`); that row takes in a maker that reads a product made the same way (palladion-e4, 2026-12-25). Until it stands, a source gives each sum a position of its own in the job's stream, and only the last of a frame has a picture to keep; the loop needs one change for it, a form whose products are always kept (agreed; its word and place with the loop's lead, and a sum is let go once the next of its chain is trusted). Graphs, keys and bytes are the same under both, so the second replaces the first without a trace. The form with several graphs a frame (`M4`) is then not needed for this.

**Refused by name at first:** cards and text in the world, light and mist in the air, glass, a package's shader on a surface, ids. Then taken up by how many authors' scenes have them (Palladion-advisor, 2026-12-25: of twelve in the wide set most have cards or text in the world, a third mist or glass): cards and text first, then mist, glass last by the clear solids' form (`scratch/clear-solids`).

**How many samples** an author never states. The frame ends where the error it states, seen through the look and at the size of the picture, is under what an eye finds; that error is itself a function of package and time, so the bytes stay the same. Step one takes a count; the rule comes with slice 2's sums, each of which reads the one before.

**Slices**
1. The two kinds and their kernel on Vulkan; a program that draws a package's frame; `classroom` against `C9`.
2. Each sum by itself: stop, go on, an edit in between, the same bytes; the longest dispatch and submission by timestamps, L4.
3. The shutter (8 moments), a moving label, a camera that moves; `gearbox`, `diorama`; the pictures for the owner.
4. Asked for from the command line as `--shutter-angle` is: a picture first, then a film. Metal after `c5/lit-metal-sky`.

## Step two: the study's form on the same kernels

Four mirrored rays a pixel in one sharp view, lamps in closed form, matte light kept in cells and key views, a denoiser: a third of a second a frame at 1080p on an L4 for polished metal, by the study's own kernels.

- **What of the one view is read as it is:** its surfaces (`engine.surfaces` of the shutter's middle, `c12/one-view`), the next surface behind each pixel's nearest, and its margin. The light goes out in `engine.lit3d.wide`'s form over those surfaces. The shutter's lookup and `engine.lens` (`c12/lens`) then read it like any lit view, and motion blur and the lens cost this step nothing. What is new to them is one picture more, what is mirrored apart from the rest, with where it stands; and the lamps' mirrored part by quarters of a pixel. Both are agreed with C12-lens-3d before they are built.
- **The denoiser: Intel's network with its published weights (Apache 2.0), run by kernels of our own.** The same bytes twice on one host then hold as for every kernel here, it runs on Metal too, it needs no second allocator and no hand-over between CUDA and Vulkan in the middle of a frame, and the weights are bytes in the lockfile. Intel's library stays the judge of our kernels, and is the way out if they can't come near its time: 39 to 117 ms a frame for three pictures at 1080p on an L4. The card's matrix instructions are tried first, on one plain layer of the network beside Intel's library on an L4, since they decide the time; under a third of its speed, the way out is chosen before the whole network is ported. Its next, smaller network is taken when it is released.
- **It closes** when the clock and the kitchen reach the study's scores (7.86 / 4.85 and 9.12 / 7.94 whole / worst place) and time, and three scenes that weren't tuned on theirs.

## Later, with what it should bring
- The sum kept on disk, so that a crash costs minutes and no hours: with `C12`'s store.
- Ray-tracing pipelines with reordering for incoherent paths: not measured here; a third less time in one report on an RTX 5090.
