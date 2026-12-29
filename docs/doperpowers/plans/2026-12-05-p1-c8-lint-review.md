# C8: Lint and Review Artifacts

Executes child `C8` of the [Phase 1 spec](../specs/2026-12-05-phase1-studio-visual-core.md#c8-lint-diagnostics-consumers-and-review-artifacts--plan), dispatched 2026-12-22; parent read at 452bdb181. Owner of this plan: session C8-lint-review.

## Purpose

An authoring agent finishes a narrated video without a person watching it. It needs two things it does not have today: to *see* every picture its video settles into without rendering and opening fourteen thousand frames, and to be *told*, at a source line, about the defects that looking has been shown to miss. The first user is `C10`'s video of 8 minutes or more.

## What the evidence says (read 2026-12-22)

Two rulings bound the checks: a check exists only for a defect class that agents looking at frames were observed to miss, or one no frame can show; and there is no rendered lint. So the checks were chosen from records, not from the spec's list.

**What agents missed after looking.** The owner's earlier production (Manim, the same work: agents writing narrated mathematics from a script, looking at frame sheets as they went) had a separate judge look at each finished film. In 77 films it recorded 182 content defects that the maker had let through. The makers' transcripts show image reads in all 77 films; that they had viewed a sheet of the failing scene itself was confirmed in two cases and is inferred for the rest. Classes are a keyword sort of the judge's text, so counts are approximate.

| Class | Defects / films | Here |
|---|---|---|
| Things printed over each other: text on text, a line through letters, a shape over a label | 31 / 25 | check |
| Past the frame's edge | 30 / 24, 25 of them text | check for text; shapes in `M3` |
| Stale: a label left behind, a readout that stopped following | 26 / 22 | the geometric part in `M3`; the meaning is for the storyboard's reader |
| Shown number against the drawing; wrong mathematics or notation | 70 | not a geometric matter: the storyboard |
| Picture still **and** voice silent | 6 / 5 | check: no frame shows it |
| Still under narration | 8 / 6 | the storyboard states it; short holds are normal |

That production's makers already had a geometric check in most of those films. It leaked because it looked at the end of a scene, and it over-reported (of 25 of its failures paired with the edit that followed, about 9 were real). Two lessons are taken from it: sweep all of time, and take its list of intended contacts seriously.

**In this repository.** `C3`'s fourth trial, a two-minute narrated lesson and its revision, had labels printed on each other, "2 years" off the frame and an equation running into the plot; today's lint said nothing. The authors saw most of these when they looked, at five sheets for two minutes of film. Both authors reported that nothing public says when a cue falls, and that they found their beats by extracting frames. Today's twelve evenly spaced cells are one look per 40 seconds of an 8-minute video.

**Today's one check is noise.** `OFF_FRAME` gives about 1,390 warnings over 44 finished scenes (`examples/` and `perf/c11/library`), one of them meant (the seeded label): grid lines a camera leaves behind, 3D surfaces judged as if they were flat, the outer parts of an illustration.

**No instance was found** of text too small to read, text shown too briefly, a pop at a cut, or timing slack as a defect, in either record. See Scope.

## Design

**Findings.** All are warnings: each can be intended, and an error that can be intended is a false alarm. Every finding carries the node, `file:line`, the text's own words or the element's key (scripts make their labels in a helper, so the line alone does not say which), the frames, and measured value against threshold.

| Code | Fires when |
|---|---|
| `TEXT_OVERLAP` | the letters of two texts meet, for 1 s or longer |
| `TEXT_STRUCK` | a stroke runs through a text's letters, or an opaque shape is painted over some of them, for 1 s or longer |
| `TEXT_PAST_FRAME` | a text partly in the frame has ink past its edge, or within a pixel of it, for 1 s or longer |
| `DEAD_AIR` | nothing on screen changes and no word is spoken for 4 s or longer, other than the closing hold |
| `JUMPS` | an element stands a fortieth of the frame's height or more away (0.2 units of the usual 8) from one frame to the next, with no motion between |
| `OFF_FRAME`, narrowed | an element is shown and never once reaches the frame |
| `NEVER_SHOWN` | an element of the scene is drawn in no frame |
| `COVERED` | an opaque shape lies over other elements in every frame they are in; told once, of the shape |
| `GOES_THROUGH` | two solids that stood apart pass through each other in the picture; told once for two things, with the worst frame and the place |

- The second is a total, so a label passed over again and again counts. Contacts are looked for every tenth of a second of the whole scene, on the letters' outlines and flattened strokes, at the opacity actually drawn: a text or stroke below half opacity is arriving or leaving, and a morph on its way into a text is letters of nothing yet.
- Intended contacts are not reported: a straight thin line drawn over a text and hardly longer than it (a strike-out; a ring or a fill is not one), a stroke hidden from the text by an opaque backing, parts of one text, axes with their own numerals, a plane's grid. A text wholly covered is taken as meant; the settled frames show it before it is covered.
- `OFF_FRAME` and `NEVER_SHOWN` speak of a source line's elements together: one finding for a line none of whose elements is ever seen, none for a grid with some lines outside. A text is judged by itself. Both are settled on every frame, strokes' width included. `NEVER_SHOWN` leaves out what has no paint of its own and what something else reads, morphs or avoids; being read never excuses an element drawn off the frame.
- **Accepting a finding.** A comment at the finding's statement or right above it, `# lint: ok CODE why`, accepts one finding: it stays in `<stem>.lint.json` with its reason and is counted apart. Where a statement has several (a helper every label comes from), the comment must name one by words of its message, `CODE[needle]`, or say `CODE[*]`. A comment that accepts nothing, or gives no reason, is itself a warning.
- **`--strict`**, on the scene script, fails the run for any warning left, the builder's and the build's among them. That run is `A1`'s verdict. `palladion lint` on a package has no script to read, so it reports and never claims it.

**The settled frames** (`settled_frames`, `cpp/daemon/lint/moments.h`). An element rests while it looks the same for a second or longer, not covered by anything opaque. The frames are the fewest that hold every rest of every element: each stands just before something leaves or changes, with all that came in by then. So a list revealed line by line is seen once, complete, and an equation that comes and goes while something else moves is seen too. Stretches that only move get a frame each 5 s of motion; a picture standing still adds none. It is a function of the package, without a device; `edit-preview` may use it to choose its first picture.

**The storyboard** (`--storyboard`): the settled frames as contact sheets of twelve cells a page, each cell captioned with its number, frame and time, and one text file, `<stem>.storyboard.md`, in two parts. *Pictures*, a row per cell: the interval it stands for, the words spoken since the cell before, and the texts that came and went since then, as displayed (a live number's chosen digits, the text a morph has become; what cannot be resolved is marked, not guessed). *Actions*, a row per action of the timeline: its frame and time, its `file:line`, and for an action pinned to the narration the word it is pinned to with that word's time and trust, as distinct from whatever is being said then. This is where a wrong number, a stale label or a cue that falls late is read. Each finding names the cell that shows it, or its own frames when none does. The default sheet keeps its frames, size and cost.

An action pinned to no word names what its start is held to: another action's end or start, or a time of its own. It is left blank where the solve alone decides. A list of every clip was planned as `--timeline` and is not built: the script is where a clip is read, and nobody asked for it.

**A strip** (`--strip A-B`, or `palladion sheet --frames A-B --cells N`): at most twelve even frames of a run on one sheet, for motion.

**The layout dump, version 1:** adds each text's words, fill, stroke, stroke width and font size to today's record, with a published JSON Schema beside the code that writes it and a test that validates real dumps against it.

Reads `C7`'s record of spoken words on `NarrationClip` (text, word offsets and times, trust); nothing here reads a lockfile.

## Milestones

- **M1, landed** (#662 and #674, in the forty-third landing): the lint, acceptance comments, `--strict`, the settled frames, the storyboard, `DEAD_AIR`.
- **M2, landed** (#685, in the forty-fourth, d4e7dee67): the strip, the dump's version 1 and its schema, what each action follows, `JUMPS`.
- **M3, measured:** three prototypes over the 44 finished scenes and five trial films (2026-12-22).
  - *Jumps:* kept. Five scenes, each a real jump, and no false alarm. `flask` (twelve particles elsewhere for one frame) and `impulse` reproduce the owner's published films, so the defect has shipped.
  - *A label left behind by the shape it stood at:* dropped. 18 reports in 8 films, none of them a defect as far as names and positions show (no picture was looked at): a dot slides along a scale whose values stay, a gear turns under its ratio.
  - *A shape resting past the edge:* dropped. 3 scenes, all meant by the same reading: a cart driving off, axes the camera has zoomed into, the outer crest of a wave. The record has five such defects in 77 films, and the storyboard shows a shape cut by the edge.

- **M4, built** (#863, on `main` with the forty-eighth): what `C3`'s third round of authors found missing. A film hidden whole under its own sky passed `--strict` (now `COVERED`); an axis's name past the edge was excused as a numeral; a label that dips past the edge and comes back was too short to count (now from 0.3 s); a backing added to a text was taken for one of its letters; words after a number that gains a digit, and an element there for two frames, were called jumps.

- **M5, built** (#897, in the forty-ninth): what `C10`'s ten-minute unit-circle film showed, a regression film. `--storyboard --every SECONDS` gives a picture each so many seconds with the words said beside it: its author cut those out of the video by hand, and they alone showed a number that came 15 s early. A screen left empty for a second or longer is now among the settled pictures; the film spoke its main sentence over one, and no cell had shown it. Two false alarms are gone: a label cut by a sliver as it passes, and the numbers outside the frame on a line that runs out of it.

- **M6, landed** (`c8/claims`, #1046, in the fifty-first): [what a film claims](../specs/2026-12-25-what-a-film-claims.md), from the record and the SDK's words (`Scene.claim`; `source=` and `unit=` where numbers and pictures come in) to its reader, a section of the storyboard. It lists the claims by what shows them, with their cells, those said to be measured or computed without a source or a model first; and, where a film claims something, the figures said and shown, the pictures and the rows that no claim is about. Nothing in it is a finding. Its first user, `science-animation`, asked for that second list, for the script's own names and for film order after reading a list made from its shot 3. A crop of the picture with the thing marked was asked for too and is not built: names and cells are to be tried on a real film first.

- **M7, counted** (2026-12-25): things in a scene that do nothing, over the films and drafts at hand, to see which deserve a check. A lamp that lights nothing: 0 of 289. An effect too weak to see: 0 of 133. An animation from a value to itself: 1, harmless. A solid that no frame shows: 9 in 7 drafts, mended where they came from. A number given to an author's shader and never read by it: real, and now `SHADER_FIELD_UNREAD`, said by the compiler of the shader (`c8/unread-fields`, for the fifty-second). "Nothing of a line is ever seen" in 3D: 8 true and 2 false over 105 states, not built.

- **M8, landed** (`c8/what-shaders-move`, with the fifty-second): what the first judged film showed (below). A film drawn by its author's own shaders was called still by lint and had 39 pictures for 78 faults; what a shader is given now counts as motion, for `DEAD_AIR` and for the storyboard, which also names the texts that came and went between two pictures and keeps its pages small.

- **M9, landed** (`c8/goes-through`, with the fifty-fourth): `GOES_THROUGH`, two solids that pass through each other where the camera sees it. Authors who look at stills miss it: it lasts a few frames beside what the shot is about, and in 2 of 14 films with solids in motion the author had not known. `C5-cinematic-3d` looked at 34 such places in all the films there were and said which it would mend: those where a thing comes out on the other side. The rule is made from those answers (`cpp/daemon/lint/src/through.h`): it reports all 6 that `C5` wants told and none of those it does not. In earlier drafts of one of those films it also names a scarf that quills and an arm go through, which is real and a matter of taste. On 14 films and drafts the rule had not seen (eight with a sea, four of them later states of films it knew) it says 3 things, all real by their pictures and all small. It works from boxes to triangles on the processor: under 2 s for most films, 2 to 4 s for one with much fur, 6 to 11 s for the hedgehog with some twenty thousand quills and seeds in the picture.
  - *Its cost mended* (`c8/through-fast`, #1221, landed with the fifty-fifth): one scene of the disc film took 139 s, because plates that a formula holds back have all their triangles in one point, and all of those were held against all of the next surface's. It takes 6 to 9 s now, on 8 cores.
  - *Known:* of surfaces that slide along each other face on face, such as rings that fit into each other, rounding decides which pairs are said to cross, so the number of pairs in the message can differ between machines. The author's statement for the line covers them all. A mend has to tell a touch from a crossing without losing a wall that cuts a sheet exactly along a seam of its mesh.

- **M10, landed** (`c8/lone-frames`, #1111, with the fifty-fourth): two things a still does not show.
  - `FRAME_ALONE`: after `--encode`, a frame unlike the frames on both sides of it while those two are alike. `C10`'s first draft had one, an orange picture for one frame, which no still shows. It works on a small picture of each frame (the mean colour of each 128 x 16 pixels), which the GPU sums beside the hashes of the rows and which is kept beside each encoded chunk, so a second encode from kept chunks says it again. What counts is in `cpp/daemon/lint/src/alone.cpp`. The message says whose the frame is, from the scene's record: an element that is otherwise in that frame alone, or the track that sets a value at once there, by its line in the script; where the record has nothing, it asks for the frame drawn by itself (`--at`), since then the engine may have drawn it wrong. It never fails an encode, and `# lint: ok FRAME_ALONE why` at the named line silences it.
    - *Evidence:* the rule was made on 31 films, 101,909 frames, and finds there the one known flash and nothing else. On 129 clips it was not made on (46,470 frames) and on the finished cut of that draft (23,464 frames) it says nothing. Of wrong tiles put in by hand (256 x 256 pixels, off by 24 codes) it finds 60 to 70 %.
    - *Cost, on palladion-l4:* nothing measurable for a flat picture at 1080p and 4K. With a shutter at 1080p the pass goes from 10.92 to 11.00 ms (8 bit) and 10.59 to 10.70 ms (10 bit): under 1 %, within the spread. About 0.2 s on one thread for a film of seven minutes.
    - *Run end to end* on l40s with the hardware encoder: the draft's scene says frame 1253 and the script's line 39, on a first encode and again from kept chunks.
    - *Not judged:* the lossless sink, and the renderer before `C12`'s.
  - The storyboard says "still 4.0 s" of a cell about which nothing on screen changes for 3 s or longer.

- **Next:** nothing is asked for. Known and not built, each waiting for a film that needs it: a noise louder than the voice, as a number after encoding; a text struck by a curve that is drawn in 3D; `SHADER_FIELD_UNREAD` said once a film instead of once a scene; `FRAME_ALONE` for the lossless sink; surfaces that only touch, for `GOES_THROUGH` (`M9`); the time that `FRAME_ALONE`'s sums take where a frame is composed, finished and coded in one pass, not measured.

- **After the pause, from "The Kitchen Goes Left"** (`C10`'s `M2b`, 11:49, drawn people in a solid house, on the fifty-fourth; reported by `C10` on 2026-12-29, not looked at here yet). Its first draft from before any review tool ran, and 91 faults that a viewer listed in the finished cut, are kept on the MacBook in `~/.local/share/palladion-c10/` (`the_kitchen_goes_left/draft/`, `viewing/kitchen/faults.md`). Lint was silent on that cut; nearly all of the 91 are about acting, which a frame shows. To do, in this order:
  1. *Frames that stand alone and were not named.* `FRAME_ALONE` named one, rightly. The author overlooked it at the end of a long log, and then found five more by comparing each frame with its neighbours (`tools_/alone.py` in the film's folder), among them a flickering corner of the house and two pots in one frame. Find out why the rule passes over them, and whether it can name them and still say nothing of the 129 clips. The warning also has to stand where an author sees it.
  2. *A caption that ends before it begins* (443.810 to 443.770) went into the `.vtt` without a word: two lines spoken at once. No frame shows it.
  3. The film judged as above, its first draft and its finished cut.
  - *It helped:* `GOES_THROUGH` named a cupboard's door that swings into its own cupboard, which no viewer had seen. At 15 frames a second it was missed, at 60 it was named.

Sound effects are rows of the storyboard's actions since `scene.add_sound` plays them (`c8/sounds`, for the forty-ninth); the warning once planned for each is dropped, as there is now a sound behind it. `C3`'s `Section` and `Caption` marks are not in the schema yet; when they land, the storyboard lists them.

## Verification

- **Seeded suite** (`cpp/daemon/lint/tests/`): for each check a scene with the defect, and next to it the nearest intended form that must stay silent.
- **False alarms:** `lint-corpus` (`ci/jobs.d/c8.toml`) runs lint over the 44 scenes and holds it to a list, both ways. Only a true finding may be listed: a seeded one, or a contact a viewer sees. First run: 4 findings where there were 1,391, one of them seeded, in 2.4 s of lint for 1,494 s of film.
- **Real defects:** the trial's three drafts and two finished films, outside the repository. First run: the overprinted labels, "2 years" off the frame and the equation in the plot are found in the first two drafts, and a remaining overlap in the third, which its author had already looked over once; nothing on the two finished films. The settled frames number 29 to 42 for films of 110 to 190 s, so about 110 cells, nine pages, for 8 minutes.
- **Cost:** lint, sheet and edit-loop time over `examples/` at each milestone, and lint on an 8-minute scene at 60 fps. The default edit loop must not get slower.

The four above are regression evidence: the checks were tuned on those scenes and drafts, so their figures close nothing.

**Judged on new films** (the owner's rule of 2026-12-23, [What counts as evidence](../specs/2026-12-05-phase1-studio-visual-core.md)). `C8` is judged on two films no check was tuned on: `C10`'s blackbody film (its video (b)) and the film on a new topic that decides `C10` (`M2b`). `C3`'s unseen lessons were to be six more; the owner put them on hold on 2026-12-24, until an agent skill for writing films exists. When they run, they are judged the same way. C8-lint-review opens none of these films before they are judged.

- *Freeze:* the checks may change until the author of the blackbody film starts. From then on they stand, and a change that a film forces makes that film a regression test, with another in its place.
- *What is judged:* each film's first complete draft, as it was before its author ran lint, and the finished film. A finished film alone cannot show a missed fault that lint had its author fix.
- *Who judges:* a session that built neither lint nor the film. It watches the render and lists the faults of the classes above before it reads lint's findings or the storyboard.
- *What is counted:* false alarms (findings that name nothing a viewer would call a fault), missed faults, and faults the storyboard does not show, each beside the number of true findings.
- *Judged so far:* the first draft of `C10`'s film about black-body light (6:12, 2026-12-25). A viewer who knew none of the checks listed 78 faults, 3 of them grave. Lint said 7 things, all `DEAD_AIR`: 3 named a place the viewer named too, 2 more a place where the viewer missed a sentence, and the words of all 7 were untrue, since a shader's picture moved there. The storyboard's 39 pictures showed 35 of the 78 faults and 1 of the 3 grave ones. After `M8`, which was made from this film and so proves nothing about others, its 111 pictures show 58 and all 3. The draft is regression evidence from here on.
- *Judged as well:* the first draft of `C10`'s disc-method film (7:16, 2026-12-26), a development scene, with the checks of the fifty-second and `GOES_THROUGH`, none made from it. A viewer listed 50 faults, 4 of them grave. Lint said one thing of its own, a pause of 4.7 s after a question put to the viewer, whom the pause was too short for: a false alarm. It missed one contact, a letter on a curve drawn in 3D, which it does not look at. The storyboard's 80 pictures show 39 of the 50 faults and all 4 grave ones; most of the other 11 are motion. In 7 places the picture stands still for 5 to 9 s while the words go on, which the table does not say.
- *The finished black-body film* (6:31, 2026-12-27), with the checks of the fifty-first, which its author had used. A viewer listed 84 faults, 5 of them grave. No finding was open; the two its author had accepted were both `DEAD_AIR`, and both said wrongly that nothing changes. The storyboard shows 46 of the faults at most. Of the 38 it does not, 24 lie in stretches of 14 s and more without a cell, because the film is drawn by shaders. With the fifty-second's storyboard no such stretch is longer than 4.8 s (nine of its ten scenes; the tenth no longer builds there, for a power of a negative number in its shader). Nothing in it calls for a new check: the texts its author left crossing touch lines that shaders draw, for 0.1 to 0.3 s. Still to be judged: `M2b`.
- *What two films cannot show:* a rate. They show whether an author of a long narrated film is helped or held up, over some 11 minutes of drawn and mixed film.

Not a pass criterion: agreement of the geometric checks with rendered pixels. They are a prompt to look, and a box a hair too large costs a look.

## Scope: the spec's list against the ruling

The spec's acceptance also names legibility, reading time, boundary pops and timing slack. No instance was found, so by the later ruling the first, second and fourth are not built: the storyboard states how long each picture holds, the sheets show size, and an infeasible timing is already a build error. A recorded miss is what would add one. Agreed with palladion-architecture-design, 2026-12-22, who amends the acceptance item; boundary pops are tried in `M3`. Safe frames per aspect are met by `TEXT_PAST_FRAME`, which reads the scene's own frame.

Waiting for `C12`: nothing in `M1`–`M3` depends on the renderer beyond the existing sheet job. The entity buffer is not used.

## Files outside C8's directories

`cpp/daemon/jobs/schema/jobs.fbs` and its generated `python/palladion/runner/jobs_fb.py`; `sheet_job`, `lint_job`, `dump_job` and one new job in `cpp/daemon/jobs/src/jobs.cpp` (on top of `edit-preview`'s #655); `cpp/daemon/cli/src/palladion.cpp`; `python/palladion/runner/__init__.py`; `docs/authoring.md`, one section on reviewing.

## Decisions

| Date | Decision | Why |
|---|---|---|
| 2026-12-22 | The plan's one review (adversarial, astra) returned eight findings, all taken | Settled frames were defined by the whole picture standing still, and lost what rests while something else moves; now by each element's own rests. An acceptance bound a source line and could hide the next real finding; now one finding. Reading a node excused its whole subtree; now it does not. The cue index moved from `M2` into `M1`. Displayed text is told from source text. The strike-out exemption covers thin straight lines only. The edge margin went from 0.05 units to a pixel |
| 2026-12-22 | Files outside C8's directories granted by palladion-architecture-design | `jobs.fbs` is appended to only, and whoever lands second regenerates `jobs_fb.py` |
| 2026-12-22 | Lint looks at every frame for `JUMPS`; an 8-minute scene at 60 fps takes about 2 s instead of 0.45 s | A place held for one frame falls between tenths of a second, and it is the case nobody finds by eye. Only a run that asks for lint pays |
| 2026-12-22 | Lint measured on 35 drafts that four authors of narrated films had made before their finished ones, replayed from their transcripts | It names nearly every overlap and off-frame text the authors had found only by reading stills, and nothing in the finished films. Two rules changed: an axis's numeral past the edge is excused only where the axis goes on too, and a text never shown is no finding when another shows the same words (it keeps a place in a layout) |
| 2026-12-23 | The freeze of the same day is lifted once, for `M4` | A film in which nothing is seen passed `--strict`. Every scene the changes were made from is one `C3` named as outside its twelve lessons, and is a regression test from here on |
| 2026-12-24 | Judged on two films instead of eight, and the freeze starts with the first of them | `C3`'s lessons wait for an agent skill (the owner). Holding the checks still while no film is being made would only keep known faults in |
| 2026-12-26 | Solids that pass through each other are looked for on the processor, by their triangles, and one finding stands for two things | No still shows it and authors miss it. What rests or works in another, a foot on the ground, a gear in its ring, is left out by how the two faces lie and how long it lasts, so that the warning is one an author acts on |
