# How fast Palladion makes a finished video, how good it looks, and what it can show

C11's record: what was timed and compared, on which scenes, and how far it carries.

**What somebody gets on one NVIDIA L4 at 1080p.** On the fifty-first landing (2026-12-26), unless a row says another:

| | Seconds | Measured on |
|---|---:|---|
| Five minutes of a new author's mathematics | 12, made again 10 | [four shots](unseen-51.md) that nobody here had seen [the day before](unseen-2.md) |
| of their science | 20, again 20 | four |
| of their 3D, under lamps | 371, again 353 | four, with real shadows and motion blur |
| of their illustrated film | 151, again 149 | one film |
| at 4K, mathematics, science, 3D and film, on the fiftieth | 27, 128, 385 and 1,144 | [the first set's shots](unseen-1-50.md), which are known here, with baked light; the film's cards take a quarter of the time since, at 1080p |
| Eight seconds of a new author's best film, on any subject | 3.4 to 75, half of them under 11 | [twelve films by lot](wide-1.md) |
| the same by the next twelve authors, who saw their pictures drawn on a card, on the way to the fifty-second | 22 to 614, half of them over 158, one refused; by the fifty-fourth 24 to 800, half of them over 135 | [twelve more](wide-2.md); by the fifty-second eight of the first twelve take 1.7 to 6 times as long too, and [the fifty-fourth](landed.md#what-the-fifty-second-took-and-what-the-fifty-fourth-gives-back) mends the waiting in it, not the light |
| Five minutes of our own library's mathematics, science, 3D and film | 7.5, 10.3, 16 to 31, 28 | [its shots](library/README.md) on the forty-seventh, whose 3D had neither blur nor lamps |
| An edit, until its picture is there, on the forty-seventh | 0.1 to 0.3 | [three scenes](edit-during-master.md), medians |
| the same while a film is being made | 0.1 to 0.5, the slowest of 120 0.9 | the same, beside three films |
| An edit to a five-minute film, until the finished file is there again | 0.9; if it moves or changes the sound 1.6 to 1.7 | [six of the library's shots](film-edit.md) |
| Eleven minutes with narration, from nothing | 16 | [eleven of them](film.md), on the forty-seventh |

*Five minutes* are 18,000 frames at 60 a second, from the built package to the closed file, by a running
daemon that sees the scene for the first time. *Again* is the same video once more, which nobody asks for but which most figures of this record are, the
library's among them. The two rows on a long film are whole commands, at 30 frames a second.

The first set's thirteen shots were unseen when [the forty-seventh](unseen-1.md) was read, and everybody has worked on what slowed them since. The second set's say how far that carries: for flat lessons all the way, for 3D under
lamps not yet, since it stands at four to six times its aim.

**The pictures.** In flat shots 99.9% of the pixels are within 3 of 255 codes of
the exact picture ([C9's comparison](../../docs/doperpowers/plans/2026-12-24-p1-c9-exact-renderer.md), six of the new
authors' shots and an example), and in [every one of 264 pictures](renderer-quality.md) the present renderer is nearer to it than the one before.
3D is held against exact pictures since 2026-12-24, [as a viewer sees it](stretch.md): on the fiftieth two of four lit scenes differ at thin edges only, and two still in polished metal.

**What it can show.** Twelve new authors made the best eight seconds they could of twelve films that people watch. Beside [the best eight seconds of free films](wide-1.md) in the same fields, three judges would rather have made ours in seven: they beat good television and institute work and lose to feature-level films,
with people, animals and fruit whose shape and surface give them away. [In motion](wide-1.md#whether-they-move-well) another judge would let six of the twelve go out: fine things such as fences and stalks break into dots in five, mostly because eight moments of the shutter are too few for them. The authors asked first for depth of field in 3D, their own surfaces on many copies, haze, and bodies that bend. A figure holds for the picture that its shots hold: the first set's 3D bakes its light into thousands of
coloured meshes, and the second set's has the shadows of one to three lamps. [Each aim names its level](../../docs/doperpowers/specs/2026-12-11-below-package-design.md), and from the second set on each figure does. And [how many things of a kind](counts.md) can move while a video is still made within its aim: thousands of shapes, letters or solid objects, but not four see-through films.

## How far to trust it

**The library's figures are not what a new author gets: theirs were 2 to 16 times
as large.** And four shots make a family's figure good to about a factor of two. [How far each
kind of figure carries](confidence.md) has the rest, and what nothing here covers.

## Which page answers what

| Kind | Question | Page |
|---|---|---|
| **Scenes by new authors** | What does somebody get whose scene nobody here has seen? | [the second set, on the fiftieth](unseen-2.md), [the first, on the forty-seventh](unseen-1.md), [how such a set is drawn, written and read](unseen.md) |
| | What do light from all round and lamps' shadows cost them? | [nine films on the fiftieth](unseen-1-light.md) |
| | What did a landing change for them, once they were known? | [the fifty-first](unseen-51.md), [the fiftieth](unseen-1-50.md), [the forty-ninth](unseen-1-49.md), [the forty-eighth](unseen-1-48.md) |
| | Is it as good as the films people watch, in any field, and what holds it back? | [twelve films on the way to the fifty-second](wide-2.md), [twelve on the fiftieth](wide-1.md), [the rules](wide.md) |
| | Has a landing made anybody's film slower? | [four whole films, before each landing](landed.md) |
| **Our own scenes** | What is in the library, and what does each shot ask of a renderer? | [library](library/README.md) |
| | Does the present renderer's lead hold on shots it wasn't tuned on? | [43 shots](renderer-transfer.md) |
| | Are its pictures as good, before and after encoding? | [22 shots against the exact area](renderer-quality.md) |
| | Does anybody see how a 3D picture differs from the exact one, in motion? | [the viewer's score, and the worst places](stretch.md) |
| **Whole productions** | What does a long narrated video take? | [eleven minutes](film.md) |
| | And after an edit? | [five minutes, edited in place](film-edit.md) |
| | How long does the script itself take? | [the first reading](../../docs/doperpowers/ledgers/2026-12-23-script-and-build-time.md), by [`script_time.py`](script_time.py) |
| **Revisions** | How much of a video does an edit encode again? | [32 videos](chunk-edits.md) |
| | How many frames does an edit leave as they were? | [edits](edits.md), [with other arguments](native-panel.md) |
| | Does the contact sheet show the edit? | [21 edits](sheet-audit.md) |
| | Does what outside authors wrote for an earlier landing still build? | [`still_builds.py`](still_builds.py), before each landing closes: on the 51st two of 42 films stopped at a new word of ours, and were cured before it landed |
| **Hard conditions** | Can an author work while a film is made? | [120 edits beside three films](edit-during-master.md) |
| | Does a daemon slow down with use? | [250 edits and 80 videos](used-daemon.md) |
| | What fills the lists of see-through 3D? | [pressure by size](resolution.md) |
| **Single mechanisms** | How many things of a kind fit in a frame? | [ten kinds on the forty-ninth](counts.md) |
| | A cache of frames against drawing again | [one shot](delivery.md), [four more](screen30/README.md), [a cue moved](cue.md), [4K](cube4k/README.md), [on a Mac](metal/README.md) |
| | Keeping work from one frame to the next | [reuse](reuse.md), [parts of a video](parts.md), [a narrated revision in lossless parts](panel/ripple.md) |
| | Can a small picture choose the way a large one is drawn? | [grid transfer](grid-transfer.md) |
| | Do frames with other keys look different? | [picture pairs](picture_pairs.md) |
| **What the owner's videos are like** | Lengths, holds, movement, repairs | [the reference panels](panel/README.md) |

The other pages on single mechanisms are from the middle of December, most of them on the renderer
before this one. Their times are history; what they say about choosing by a proxy still holds, and
[confidence](confidence.md) uses it.

## How a figure gets on a page

- **The clock is the user's:** from the command's start to its end, with the file closed. A clock inside the
  daemon or on the GPU explains a figure and never is one.
- **The machine is ours alone meanwhile,** under `tools/measure --quiet-gpu`, and the page names host and commit.
- **The record lies beside the page,** and a test works out from it what the page says:
  `tools/env python3 -B -m pytest -q perf/c11`.
- **A shot that was looked into is a development shot from then on.** It can show that a change helped it, not that an aim is
  met. The AMC 10 series and the three anchor chapters (`precalc-unit-circle`, `ap2-u15c01-blackbody-photoelectric`,
  `calcab-u8c05-disc-method`) are kept for the end: nobody tunes, forecasts or chooses by them.
- **What can't be made is named beside the figure,** never left out in silence.

[How a paired trial is planned, run and read](trials.md) describes `bench.py`, its gate jobs and the formats of its
records. [Forecasting another production](prediction.md) is the protocol for a prediction made before a measurement.
