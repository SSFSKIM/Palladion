# From a saved edit to a correct picture in 0.1 seconds

> **Status, 2026-12-23:** on an Apple M2 Pro an edit's correct picture is there after 78 to 204 ms on seven of the eight scenes, and after 288 on 10,000 shapes. Two of the eight are under 0.1 s, a third takes 102 ms. Steps 1, 2, 3 and 5 are built (#653–#655, #693, #723, #727, #737, #769, #773, #779, #787–#789, #809), as are edits beside a running master (#819) and a film written as a list of shots (`2026-12-22-film-of-shots-design.md`). Step 4 was tried and is closed. The whole authoring core in C++ is set aside.

**The owner's rulings, 2026-12-22.**
1. *May one ready Python process stay in memory between runs?* "Yes, keep one ready (Recommended)". As asked: the SDK loaded and no scene in it, each edit still built in a clean process, gone when the daemon goes, about 100 MB, with `python3 scene.py` unchanged and used when the ready one is missing. The root spec's `I5` says so.
2. *What is the 0.1 s measured on?* "One frame, new command (Recommended)": `palladion preview scene.py --at SECONDS` writes that frame first, then the contact sheet, which is timed separately.
3. *May a film be written as a list of shots, so that an edit runs only the shot it changed?* "Yes, build it (Recommended)". One long scene stays allowed; plain cuts first.

**Binding.** No process that has built a scene builds another. A package never depends on an earlier build. The author sees the same errors, source lines, arguments, environment and exit codes as from `python3 scene.py`.

**In short.** One spare Python process waits with the SDK loaded, and each edit uses it up: 0.3 to 0.35 s less on every edit. Expressions are made in C++. Only what the asked frame needs is written and drawn, with the whole scene built beside it. What is left is mostly Python: the script and the compile, spread evenly over the SDK with no function that stands out.

## Where the time goes

**On the Mac mini (Apple M2 Pro),** the nearest we have to the owner's machine: save to correct picture, one 1080p frame, the mini to itself, medians of 7 in ms. "46th" is 9130c9071, "47th" the 47th landing's tree of 2026-12-23 with #819:

| Scene | 46th | **47th** | 47th, a fresh Python instead | script | compile | build | frame |
|---|---:|---:|---:|---:|---:|---:|---:|
| expr_surface | 95 | **78** | 218 | 27 | 10 | 1 | 10 |
| vertex_form | 124 | **85** | 239 | 37 | 12 | 4 | 6 |
| live_tangent | 129 | **102** | 256 | 57 | 16 | 3 | 6 |
| illustration | 182 | **133** | 278 | 64 | 15 | 13 | 18 |
| recap | 168 | **149** | 302 | 48 | 66 | 4 | 4 |
| classroom (3D) | 166 | **161** | 300 | 108 | 7 | 9 | 11 |
| formula | 208 | **204** | 342 | 110 | 56 | 4 | 6 |
| 10,000 shapes | 437 | **288** | 433 | 98 | 53 | 49 | 65 |

- **What is left is the script,** a third to two thirds of every row; then the compile of the lesson scenes. Building the package and drawing the frame are 10 ms together on most.
- About 20 to 30 ms belong to none of the four. About 12 of them are the hand-over from the save to the script's first line, traced on the mini: half of it is starting the command, 3 to 6 the ready process's copy, 2 the keeper's look at the files. At most 4 or 5 of those could go, for more parts to go wrong, so they stay.
- The contact sheet is there 60 to 100 ms after the picture (illustration 180, the shapes 220).
- A film of eleven shots (11 minutes) builds in 0.81 s, its sheet in 1.04 and one frame of it in 0.84; the shots one by one take 3.7 s.

**On the quiet L4 host,** two days older, before the 46th landing's last rows and the 47th's:

Save to first picture (one 1080p frame) from outside, a colour edit, medians in ms (`perf/c11/edit_preview.py`, quiet L4, 2026-12-22). "Before" is `python3 scene.py --at` on the morning of that day; the rest is a7528a9c4, steps 1, 2, 3 and 5's first half on the 44th landing.

| Scene | before | now, no spare ready | **now** | script | compile for one frame | package build | frame |
|---|---:|---:|---:|---:|---:|---:|---:|
| expr_surface | 417 | 462 | **111** | 33 | 24 | 4 | 35 |
| vertex_form | 551 | 559 | **192** | 70 | 44 | 29 | 35 |
| live_tangent | 563 | 565 | **214** | 98 | 49 | 12 | 41 |
| classroom (3D) | | 660 | **326** | 245 | 14 | 12 | 44 |
| illustration | 653 | 694 | **337** | 104 | 39 | 62 | 123 |
| recap (one lesson scene, 48 s) | 1247 | 737 | **386** | 126 | 206 | 17 | 23 |
| formula (one lesson scene) | 1107 | 881 | **511** | 272 | 178 | 16 | 32 |
| 10,000 shapes | 1299 | 1411 | **1052** | 197 | 191 | 252 | 404 |

- The contact sheet is complete 146 to 211 ms after the picture (illustration 508, the shapes 696).
- **The machine matters.** The L4 host's processor (Xeon, 2.2 GHz) runs this Python about 2.5 times slower than palladion-cpu's (EPYC 9B45), where recap's script and compile take 43 and 84 ms and formula's 94 and 74. So the L4's figures can't be read as the owner's; the Mac's are the ones to judge by.
- **No function stands out** (sampled over six lesson scenes). Of the script: `vmobject` 11%, values 8, `handle` 6, number lines 6, nodes 6, placement 4, and about 9% waiting for the daemon to measure text. Of the compile: handing the state from one play to the next about 30%, what is present when 17%, writing 14%. The scene's own code is about a tenth of the script.

## The steps

**1. A spare process.** After the first `palladion preview`, one Python process waits with the SDK imported and nothing built in it. An edit turns it into an ordinary run of the script, and the next spare starts when that run ends. So every build still has a process of its own. `python3 scene.py` stays as it is.
- *Saves* about 310 ms on every scene.
- *Parts:* `python/palladion/runner/spare.py` is the waiting Python. Its parent is a small native process, the keeper (`cpp/daemon/cli/src/preview.h`, 5 MB), which starts it, hands it the script, and gives the command the run's exit status. It is outside `palladiond`, so a daemon that dies takes no script with it, and it leaves with the daemon. `palladiond` itself did not change.
- *When the run is a fresh one instead:* there is no spare yet, or it is in use; a file it loaded has changed; the caller's Python, limits or start-up environment are not the spare's. A script whose import path leads to another copy of a loaded module, or to another checkout's SDK, gets that one, from disk.
- *Shown on Linux and macOS:* all 18 supported examples and about 30 small scripts give the same package, exit status, stdout and stderr as `python3 scene.py`; the scripts fail in eight ways, forget an import, read their standard input, or die by a signal (`test_preview.py`). The spare is as fast as forking a ready process, which I tried first.
- *Costs:* the next spare takes about 0.2 s to be ready (palladion-cpu), so a second edit within that time, or a second build at once, pays part or all of the old start.
- `report.json` says which process built the scene, and how long the script itself took.

**2. Expression nodes in C++** (#653). The class, its arithmetic and its intern table, with the same code in Python where there is no build. A build makes hundreds of thousands of them.
- *Measured on the L4, a private branch:* recap 885 → 639 ms, formula 776 → 690, vertex_form 216 → 172, live_tangent 226 → 197; the others stay as they are. Same graphs, same packages.
- *Smaller repeated work goes with it* (#666 took a third of recap's Python calls). Compiling the present Python through Cython was tried: 9–15%, because the cost is in how the data is held.

**3. Write only what the asked frame needs** (#723). `--at` wants one frame. The compile decides everything over the whole timeline, as always; then it traces, writes, builds and draws only the nodes and clips that frame reaches (`Scene.to_wire(at=...)`, `python/palladion/timeline/oneframe.py`).
- *What a frame reaches* follows the evaluator's own rule (`ClipGraph::in_force`), (`python/palladion/core/reach.py`) backwards from what shows at the frame: the clip that runs there or the last one that holds, what it starts from, and every read at the instant it is taken. What depends on every frame before it (an updater's steps, a spring, a trail, a layout with poses) is taken whole. So no scene is left out for what it uses.
- *Shown:* 936 of 936 frames of 39 scenes (24 each) have the whole package's `frame_key`, a hash of the values drawn, as have all 141,232 frames asked of the test suite's scenes (`timeline/tests/oneframe_plugin.py`, to be run again when the compile changes). The whole wire is the same bytes before and after.
- *Quiet L4, 1080p, script + compile + build + frame without the command's own 10 ms or so, medians of 7, in ms:* recap at 8 s 602 → 352 and at 20 s 604 → 373, formula at 12 s 639 → 518 and at 30 s 645 → 535, linearity 512 → 371, thin_film 812 → 677; vertex_form (135) and live_tangent (159) stay as they are, since nearly all of such a short scene is on screen: their script takes 55 and 79, the compile 34 and 41, the package 17 and 13, the frame 28 and 26. In C11's 11-minute film the compile still takes 1.8 of 2.1 s, since it decides over the whole film (palladion-cpu, not a quiet timing). Build and frame together are now 40 to 60 ms in the lesson scenes, whatever the scene's length.
- *A copy of the process does it* (`fork`, `runner/first.py`), beside the whole build. An author's functions run while a scene is written, so doing both in one process spent what a script gives once: its random draws, a recorded bake, the edits it is warned of. This way the whole build is the one without `--at`, to the byte and to the last warning, each process still builds once, and neither waits for the other. A script with threads of its own is not copied.
- *The whole build says whether it was the frame*, by the render key. The same key: the picture stands. Another: it is drawn again in its place, the run says so, and `report.json` has it as our fault (`first_frame.same`). A copy that fails, dies or hangs leaves the picture to the whole build, and the report says why (`first_frame.none`).
- *Not taken: leaving out the plays after the frame as well.* Measured again on this version (palladion-cpu): it saves a median of 45 ms for a frame a quarter into the scene, 25 to 30 at the middle and 10 at three quarters. About 4 pictures in 100 had another key, nearly all with the same pixels, and one of `shear` was visibly wrong until it was replaced. Stopping the script itself at the frame saves nothing: 31 of 43 scenes state their whole timeline in one last expression.

**4. Resume the script from just before the edit: tried, closed.** The run executes the scene's body statement by statement and calls `fork()` at a few points; the copies sleep, and an edit wakes the last one before the first changed statement.
- *Measured on the quiet L4, clean run against sleeping copies, save to picture in ms:*

| | the colour edit | a new line at the start | in the middle | near the end |
|---|---:|---:|---:|---:|
| recap | 442 → 376 | 440 → **535** | 437 → 431 | 452 → 379 |
| formula | 584 → 511 | 561 → **759** | 562 → 547 | 562 → 495 |
| illustration | 374 → **447** | 334 → 248 | 332 → 248 | 336 → 248 |
| the 11-minute film, by shot | | 5718 → 5925 | 5728 → 4635 | 5734 → 2743 |

- *Why it is not worth it:* it helps the script and never the compile, a third to a half of a lesson scene's time. Edits near the top become slower, since the run also makes the copies. The copies hold 110 to 260 MB.
- *On the Mac* they save 7 to 35 ms on most edits and lose up to 37 on some, against a clean run that is already short.
- It would come back if scripts became long while compiles stayed short. Several processes that hold part of a scene would then be the owner's decision; the owner has not been asked. A film made of shots (#734) gives long films the same gain without them.

**5. Cheaper objects and compiles,** for every edit.
- *Done* (#727, #737): the same objects and plays with less repeated work, a timing solve that does not grow with a film's length, a higher garbage-collection threshold. 4 to 20% of script and compile on the lesson scenes; the film's solve 163 → 15 ms. The packages are the same to the byte.
- *Done* (#769): an unchanged text or equation is not measured by the daemon again at every edit, and the timing solve runs in the SDK's process. Script and one-frame compile together 10 to 24% less on the lesson scenes (palladion-cpu).
- *Done, the last stretch in C++* (#787): the expression graph is numbered and written by the native module. The raindrop film's compile 847 → 241 ms and its script 1,333 → 384; lesson scenes gain a few ms. `--at` on a plain `core.Scene` writes one frame too (#788).
- *Done, the end of a run:* Python took a scene apart node by node as the process ended, only to give the memory back: 50 to 120 ms for a lesson, 0.7 to 1.0 s for the 11-minute scene. The process now leaves it (`gc.freeze` in an exit handler); a script that still holds a file open for writing ends as before.
- *Done, beside Python* (#773, #779, #784, #789): validation, the evaluator's read graph and the package's encoding follow plans made once from the schema (package build: whole recap 31 → 16 ms, raindrop 864 → 363); the picture is on disk before the frame cache's entry, and the reply doesn't wait for the entry.
- *Done, an edited package is opened once* (#809): the daemon keeps the packages it built or checked last, and a new one's evaluator is prepared while its file is written. Opening one for a frame went from 16.4 to 1.5 ms for Classroom and from 115 to 0.5 for recap.
- *Set aside: the whole core in C++.* Moving only the property, point and placement classes saves about 25% of Python time at best (they hold 41% of the script and 18% of the compile), under the 30% I had set as the least worth a second implementation. A port that pays is the whole core, about 50,000 lines of Python whose compile still changes weekly; C3 advises against it now. It comes back when the compile has settled. What can move before then is the end of it, where the input can be frozen and the output compared byte for byte.
- *Tried and dropped:* Python 3.14 and 3.15, with and without the JIT (within 5% of 3.12); the unchanged SDK through Cython (9 to 15%). A process kept warm by earlier builds, which the rule above forbids, would gain 14% at most, and only when it had built the same scene before: a further reason to leave the rule alone.

**An edit beside a running master** (#819). `palladiond` ran one job at a time, so an edit waited for whole stretches of a master's video. Now what needs no GPU (measuring, building, checking) runs beside the drawing, a master lets an edit's frame go first, and once masters have been held up for 10 s in all they get as long a turn.
- *Quiet L4, 1080p, save to picture:* 0.42 to 0.85 s beside any master measured, with one author or two; before, 2.2 to 34 s. The eleven-minute film's master takes 16.3 s beside two authors and 14.2 alone; before, over 124 and 21. (benchmark-evidence-audit, `perf/c11/edit_during_master.py`)
- *Limit:* while several authors keep the device busy without a gap, a master gets about one chunk each 10 s.

**6. Building at the save,** before the command arrives. In the little data we have, 72 of 85 agent runs edited and ran in one command, so it would help few of them; it helps a person with an editor open. **Not now**; the other steps do not change if we add it. It would show a picture only if the script, its imports and its assets still match what was built, cancel a build when a newer save arrives, and let a running export go first (palladion-e4 has agreed the interface).

## Measured and dropped

- **A compile that remembers each animation's result.** At the most it skips 407 of recap's 621 ms, 190 for a text edit, about 120 of formula's 292, and none of the script; finding what is unchanged costs extra. Step 3 skips more, and has no memory that could be out of date.
- **Building in sections,** one per cue or play. It skips most of the compile and none of the setup every section shares (308 of formula's 312 ms), and the author has to write the scene that way. It waits until a long scene needs it.
- **The daemon keeping what is unchanged,** as a step of its own: with step 3 the package is small.
- **A smaller first picture** (960x540). It saves 15–30 ms (70 on the 10,000 shapes). Keep it as the existing `--size`, not the default.
