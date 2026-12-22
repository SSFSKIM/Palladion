# From a saved edit to a correct picture in 0.1 seconds

> **Status:** step 1 approved by the owner on 2026-12-22, through Palladion-advisor's question sheet (rulings below), and built. The steps after it are the plan; each starts with its own small test. Step 4 keeps several sleeping processes, which the owner has not been asked about yet.

**The owner's rulings, 2026-12-22.**
1. *May one ready Python process stay in memory between runs?* "Yes, keep one ready (Recommended)". As asked: the SDK loaded and no scene in it, each edit still built in a clean process, gone when the daemon goes, about 100 MB, with `python3 scene.py` unchanged and used when the ready one is missing. The root spec's `I5` says so.
2. *What is the 0.1 s measured on?* "One frame, new command (Recommended)": `palladion preview scene.py --at SECONDS` writes that frame first, then the contact sheet, which is timed separately.

**Binding.** No process that has built a scene builds another. A package never depends on an earlier build. The author sees the same errors, source lines, arguments, environment and exit codes as from `python3 scene.py`.

**In short.** Keep one spare Python process ready with the SDK loaded; each edit uses it up, and the next one starts behind it. That alone removes 0.3 s from every edit. Then make expressions in C++; compile only what the asked frame needs, with the whole compile following behind it; resume the script from a sleeping copy taken just before the edit; and make objects cheaper, for the edits that still rerun everything.

## Where the time goes

Save to first picture (one 1080p frame) from outside, colour edit, in ms, medians of 7 (`perf/c11/edit_preview.py`, 2026-12-22, with #653–#655 and #666). The L4 host was quiet; the Mac mini had a load of 8 to 20 from other work.

| Scene | L4: `python3 scene.py --at` | L4: `palladion preview` | Mac: `python3 scene.py --at` | Mac: `palladion preview` |
|---|---:|---:|---:|---:|
| expr_surface | 417 | **91** | 269 | **89** |
| vertex_form | 551 | 216 | 332 | 157 |
| live_tangent | 563 | 226 | 379 | 174 |
| illustration | 653 | 324 | 390 | 212 |
| formula (one lesson scene) | 1107 | 776 | 540 | 387 |
| recap (one lesson scene, 48 s) | 1247 | 885 | 703 | 487 |
| 10,000 shapes | 1299 | 960 | 715 | 583 |

The contact sheet is complete 0.1 to 0.6 s after the picture. The parts of `palladion preview` on the L4:

| ms | script | compile | package build | frame |
|---|---:|---:|---:|---:|
| expr_surface | 33 | 18 | 3 | 30 |
| vertex_form | 120 | 38 | 16 | 34 |
| live_tangent | 130 | 45 | 12 | 32 |
| illustration | 108 | 39 | 59 | 109 |
| formula | 334 | 277 | 98 | 55 |
| recap | 135 | 566 | 83 | 92 |
| 10,000 shapes | 204 | 201 | 228 | 316 |

With the SDK loaded, the script's own time is nearly all the SDK making objects: about 270 of formula's 312 ms (sampled), the scene's own code about 35. Formula spends 308 of them before its first play. On recap, a third to a half of the compile looks at the whole scene and the rest writes each animation's clips.

## The steps

**1. A spare process.** After the first `palladion preview`, one Python process waits with the SDK imported and nothing built in it. An edit turns it into an ordinary run of the script, and the next spare starts when that run ends. So every build still has a process of its own. `python3 scene.py` stays as it is.
- *Saves* about 310 ms on every scene.
- *Parts:* `python/palladion/runner/spare.py` is the waiting Python. Its parent is a small native process, the keeper (`cpp/daemon/cli/src/preview.h`, 5 MB), which starts it, hands it the script, and gives the command the run's exit status. It is outside `palladiond`, so a daemon that dies takes no script with it, and it leaves with the daemon. `palladiond` itself did not change.
- *When the run is a fresh one instead:* there is no spare yet, or it is in use; a file it loaded has changed; the caller's Python, limits or start-up environment are not the spare's. A script whose import path leads to another copy of a loaded module, or to another checkout's SDK, gets that one, from disk.
- *Shown on Linux and macOS:* all 18 supported examples and about 30 small scripts give the same package, exit status, stdout and stderr as `python3 scene.py`; the scripts fail in eight ways, forget an import, read their standard input, or die by a signal (`test_preview.py`). The spare is as fast as forking a ready process, which I tried first.
- *Costs:* the next spare takes about 0.2 s to be ready (palladion-cpu), so a second edit within that time, or a second build at once, pays part or all of the old start.
- `report.json` says which process built the scene, and how long the script itself took.

**2. Expression nodes in C++.** The class, its arithmetic and its intern table, with the same code in Python where there is no build. A build makes hundreds of thousands of them.
- *Measured on the L4, a private branch:* recap 885 → 639 ms, formula 776 → 690, vertex_form 216 → 172, live_tangent 226 → 197; the others stay as they are. Same graphs, same packages.
- *Smaller repeated work goes with it* (#666 took a third of recap's Python calls). Compiling the present Python through Cython was tried: 9–15%, because the cost is in how the data is held.

**3. Compile only what the asked frame needs.** `--at` wants one frame. A play that ended before it matters only through the state it leaves, and a play that starts after it not at all.
- *The least it could cost, on the L4 with step 2's nodes* (every play dropped but one, what earlier plays had shown added as standing objects, so the pictures are wrong and the costs are not): recap's compile 313 → 10 ms at the median and 44 at most, package 82 → 4, frame 91 → 26; formula's compile 201 → 16 and 32, package 97 → 5, frame 57 → 30. Finding the state is not in these.
- *The state comes from the list of changes the compiler itself lowers* (`timeline/settled.py` answers a plain read after a play from it), not from rules of its own.
- *The whole compile always follows.* Where its frame differs, it replaces the quick one without the author doing anything, and the scene, the time and the property are recorded as our fault. A quick picture never reaches the contact sheet, a video or the frame cache.
- *A scene that uses what this does not cover* (first of all: updaters, and animations that outlive their play) goes to the whole compile. How often the examples and the library scenes do, and why, is counted beside the milliseconds: a quick path that lessons rarely take buys nothing.
- *Smallest test:* recap and formula at many times, the quick frame equal to the full one.

**4. Resume the script from just before the edit.** The run executes the scene's body statement by statement and calls `fork()` at a few points; the copies sleep. An edit wakes the last one before the first changed statement. What that statement and everything after it make is made anew; what stands above it is already there.
- *Not yet approved:* it keeps several processes that hold part of a scene. The binding rule above still holds in the sense that matters, since a copy only ever continues the text it has already run, but the owner decides.
- *Costs, measured:* `fork()` 1.0 ms on the L4 and 1.2 on the mini, waking under 0.1. What eight copies hold after a whole script is not measured yet.
- *Script time left by where the edit falls (L4):* formula 331 in all, 232 from the first quarter of the body, 27 from the middle, 14 from the last quarter; recap 114, 45, 37, 28.
- *With step 3, my sum of the medians:* about 75 to 95 ms on both scenes for an edit from the middle on. An edit to a constant or a helper at the top still reruns the script: about 390 on formula, 165 on recap.
- *What could rule it out:* numpy or the SDK misbehaving in a copy on macOS; a script that reads files, the clock or random numbers; a changed line count above code that has already run (its source positions would be old).

**5. Cheaper objects,** for the edits step 4 does not help: node properties, points and placement, with C3. Perhaps in C++; the private test is the node and property classes, stopped if Python time does not fall by 30% or any byte differs.

**6. Building at the save,** before the command arrives. In the little data we have, 72 of 85 agent runs edited and ran in one command, so it would help few of them; it helps a person with an editor open. **Not now**; the other steps do not change if we add it. It would show a picture only if the script, its imports and its assets still match what was built, cancel a build when a newer save arrives, and let a running export go first (palladion-e4 has agreed the interface).

## Measured and dropped

- **A compile that remembers each animation's result.** At the most it skips 407 of recap's 621 ms, 190 for a text edit, about 120 of formula's 292, and none of the script; finding what is unchanged costs extra. Step 3 skips more, and has no memory that could be out of date.
- **Building in sections,** one per cue or play. It skips most of the compile and none of the setup every section shares (308 of formula's 312 ms), and the author has to write the scene that way. It waits until a long scene needs it.
- **The daemon keeping what is unchanged,** as a step of its own: with step 3 the package is small.
- **A smaller first picture** (960x540). It saves 15–30 ms (70 on the 10,000 shapes). Keep it as the existing `--size`, not the default.
