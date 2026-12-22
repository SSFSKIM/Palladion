# From a saved edit to a correct picture in 0.1 seconds

> **Status:** step 1 approved by the owner on 2026-12-22, through Palladion-advisor's question sheet (rulings below). Steps 2 to 4 are the plan, and each starts with its own small test; moving SDK parts to C++ has not been put to the owner and waits for step 2's. Section 5's proposal is palladion-architecture-design's.

**The owner's rulings, 2026-12-22.**
1. *May one ready Python process stay in memory between runs?* "Yes, keep one ready (Recommended)". As asked: the SDK loaded and no scene in it, each edit still built in a clean process, gone when the daemon goes, about 100 MB, with `python3 scene.py` unchanged and used when the ready one is missing. The root spec's `I5` says so.
2. *What is the 0.1 s measured on?* "One frame, new command (Recommended)": `palladion preview scene.py --at SECONDS` writes that frame first, then the contact sheet, which is timed separately.

**Binding.** No process that has built a scene builds another. A package never depends on an earlier build. The author sees the same errors, source lines, arguments, environment and exit codes as from `python3 scene.py`.

**In short.** Keep one spare Python process ready with the SDK loaded; each edit uses it up, and the next one starts behind it. That alone removes 0.3 s from every edit. Then cut the SDK's own work: first the repeated work, then its scene objects and compile from Python to C++, in parts. Then let the daemon keep what an edit did not change. Building long videos in sections solves another problem: it makes a 5-minute video cost what one scene costs.

## Where the time goes

Save to first picture (one 1080p frame), colour edit, in ms, **on the L4 host** with a warm daemon. An author works on a Mac, whose Python is probably much faster; those figures are pending (measured later today). The first three columns are measured. The third adds up parts measured separately, and leaves out the command itself: about 5 ms if it is a small compiled one (estimate), about 20 through `python3`. The last two are **my estimates**. Bold is under 0.1 s.

| Scene | Main this morning | With the three PRs | + spare process, expression nodes in C | + scene objects and compile in C++ (est.) | + daemon keeps what is unchanged (est.) |
|---|---:|---:|---:|---:|---:|
| expr_surface | 479 | 411 | **72** | **60** | **60** |
| vertex_form | 691 | 563 | 170 | **95** | **85** |
| live_tangent | 672 | 574 | 199 | 100 | **95** |
| illustration | 899 | 643 | 298 | 210 | 120 |
| formula (one lesson scene) | 1366 | 1161 | 750 | 360 | 260 |
| recap (one lesson scene, 48 s) | 1691 | 1364 | 809 | 400 | 275 |
| 10,000 shapes | 2476 | 1334 | 969 | 710 | 310 |

The third column splits into Python / native build / opening and drawing: recap 616 / 83 / 109, formula 589 / 99 / 62, 10,000 shapes 393 / 230 / 346, live_tangent 155 / 11 / 33. The columns with the PRs also include #648, which makes building and opening cheaper on long scenes. Clocks were held for them; that is worth at most about 10 ms on one frame, and 35–50 on the 10,000 shapes.

**The goal needs a machine beside it.** The same Python takes about 2.6 times longer on the L4 host than on palladion-cpu (recap 616 against 239 ms). I propose: 0.1 s for a short scene on every machine, and for a one-minute lesson scene on the Mac an author works on.

**Contact sheet.** After the third column it is complete at 0.18 s (expr_surface) to 0.99 s (recap), 1.6 s for the 10,000 shapes. It opens the same package a second time; one job for both saves about 80 ms on recap.

## The steps

**1. A spare process.** After the first `palladion preview`, one Python process waits with the SDK imported and nothing built in it. An edit turns it into an ordinary run of the script, and the next spare starts when that run ends. So every build still has a process of its own. `python3 scene.py` stays as it is.
- *Saves* about 310 ms on every scene.
- *Parts:* `python/palladion/runner/spare.py` is the waiting Python. Its parent is a small native process, the keeper (`cpp/daemon/cli/src/preview.h`, 5 MB), which starts it, hands it the script, and gives the command the run's exit status. It is outside `palladiond`, so a daemon that dies takes no script with it, and it leaves within two seconds of the daemon. `palladiond` itself did not change.
- *When the run is a fresh one instead:* there is no spare yet, or it is in use; a file it loaded has changed; the caller's Python, limits or start-up environment are not the spare's; the script's import path leads to another copy of a module already loaded. A script that puts another checkout's SDK first gets that SDK, from disk.
- *Shown on Linux:* all 18 supported examples and 25 small scripts give the same package, exit status, stdout and stderr as `python3 scene.py`; the scripts fail in eight ways, forget an import, read their standard input, or die by a signal (`test_preview.py`). The spare is as fast as forking a ready process, which I tried first.
- *Costs:* the next spare takes about 0.2 s to be ready (palladion-cpu), so a second edit within that time, or a second build at once, pays part or all of the old start.
- `report.json` says which process built the scene, and how long the script itself took.
- *Still to come:* the Mac; expression nodes in C, which go with it (187 ms on recap, 55 on formula, nothing on 10,000 shapes, same bytes on all 30 edits tried).

**2. Less work in the SDK, then its scene objects and compile in C++.** What is left in Python is spread thin: on recap no function takes over 4%, but about 75% is the SDK's own objects, expressions and compile.
- *First, repeated work.* One build of recap made 3.9 million calls for 321 objects and 1,876 animation clips. Five small changes, with the same bytes, removed a third of the calls: recap 237 → 204 ms on palladion-cpu, formula 220 → 208 (#666). There is more of this kind.
- *Compiling the present Python is not enough:* 39 of its modules through Cython gave the same bytes and only 9–15%. The cost is in how the data is held.
- *Then C++.* It took about a sixth of the time for writing and a quarter for expression nodes. The author's functions stay Python.
- *Why before remembering results per object:* it has no memory, so nothing can be out of date. It helps every kind of edit, first runs and long videos. Remembering skips only per-object work. On recap over half the compile looks at the whole scene, and a script that makes 10,000 objects still has to make them. A text edit changes 40–50% of recap's and formula's bytes. My estimate for remembering alone, in place of this step: about 580 on recap, 490 on formula, no gain on the 10,000 shapes.
- *Smallest test:* the node and property classes and two compile passes in C++, private, on recap. Stop if Python time does not fall by 30%, or any byte differs.
- *Agreed with C3:* the storage can move after the 42nd landing, behind a small read interface that C3's code switches to.

**3. The daemon keeps what is unchanged.** It builds and opens each package from nothing. A colour, position or timing edit leaves 97–100% of the bytes as they were. The result must equal a fresh build's, byte for byte.
- *Smallest test:* count, per edit, the compiled tables whose inputs are unchanged. Stop below 80% on recap.

**4. Remembering unchanged objects,** on top of step 2, if recap and formula are still too slow. In C++ the comparison is cheap. *Smallest test:* stop if finding what is unchanged costs a third of what it saves, or any package differs.

**5. Sections,** for videos over about a minute. A 5-minute video takes 9.7 s per edit and a 10-second one 0.2 s with a ready process, before any of the PRs. Opening its package takes 247 ms after #648. Sections do not help recap or formula, whose objects stay on screen throughout. They need the script and compile skipped as well, and authors must state what carries over between sections. The owner deferred this on 2026-12-06; palladion-architecture-design is preparing that proposal.

**6. Building at the save,** before the command arrives. In the little data we have, 72 of 85 agent runs edited and ran in one command, so it would help few of them; it helps a person with an editor open. **Not now**; steps 1–3 do not change if we add it. It would show a picture only if the script, its imports and its assets still match what was built, cancel a build when a newer save arrives, and let a running export go first (palladion-e4 has agreed the interface).

## Tried and dropped

- **Building only what the first picture shows.** At a middling frame recap still needs 65% of its expressions, at a late one nearly all. The 10,000 shapes and illustration need everything at any frame.
- **Resuming the script from the changed line.** It can save only the script's own body, never the compile behind it, and nothing when the edit is near the top.
- **A smaller first picture** (960x540). It saves 15–30 ms (70 on the 10,000 shapes). Keep it as the existing `--size`, not the default.
