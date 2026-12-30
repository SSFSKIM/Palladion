# From a saved edit to a correct picture in 0.1 seconds

> **Status, 2026-12-27:** in the 50th landing, on an Apple M2 Pro, an edit's correct picture is there after 80 to 145 ms on seven of the eight scenes, and after 350 on 10,000 shapes: slower than the 48th's 67 to 140 and 266 (why, below). Of whole shots as agents write them, those of up to ten seconds take a median of 78 ms on a slower machine, and the lesson-length ones 251, most of it the running of their script. Steps 1, 2, 3 and 5 are built, as are edits beside a running master (#819) and films written as a list of shots (`2026-12-22-film-of-shots-design.md`): a five-minute film's finished 1080p video is there 0.89 s after an edit to one shot's picture. Step 4 was tried and is closed. The whole authoring core in C++ is set aside.
>
> **What we aim at next:** *every lesson-length shot that agents write* under 0.1 s on that machine. Our eight scenes were the aim before, and they are kinder than what authors do: the edit there changes one colour and moves no line. The way there is the script, 50 to 85% of such a shot's wait. #1050 takes a third off it where an edit moves the lines and a tenth where it doesn't, and #1074 another eighth. The profile is flat after them, so the next gain asks for a design: placed texts and equations that keep their boxes until something writes to them (reads of boxes are a seventh of the script), then the state after each play (a ninth). For a flat scene of 10,000 shapes it is a picture drawn from what the last edit left; for a film's edit 0.5 s, 1 s where its sound moves. Reaching one is a reason to set the next.
>
> **For cinematic films we aim at 0.5 s on that machine,** from the save to the picture. With the 55th 4 of 21 films are there and the median is 1.2 s.
>
> **On pause since 28 December, at the owner's word.** What is open, in the order I would take it up, is at the end: "When the work goes on".
>
> **Since 27 December cinematic 2D and 3D shots count as much as lessons.** Palladion is an engine for any animation and effect, and all our figures were of lessons. Measured, such shots are far slower: "Cinematic shots", below.

**The owner's rulings, 2026-12-22.**
1. *May one ready Python process stay in memory between runs?* "Yes, keep one ready (Recommended)". As asked: the SDK loaded and no scene in it, each edit still built in a clean process, gone when the daemon goes, about 100 MB, with `python3 scene.py` unchanged and used when the ready one is missing. The root spec's `I5` says so.
2. *What is the 0.1 s measured on?* "One frame, new command (Recommended)": `palladion preview scene.py --at SECONDS` writes that frame first, then the contact sheet, which is timed separately.
3. *May a film be written as a list of shots, so that an edit runs only the shot it changed?* "Yes, build it (Recommended)". One long scene stays allowed; plain cuts first.

**Binding.** No process that has built a scene builds another. A package never depends on an earlier build, but for what is found by its whole content: a function that its author marks `@P.cached` (#889, `2026-12-23-kept-results-design.md`). The author sees the same errors, source lines, arguments, environment and exit codes as from `python3 scene.py`.

**In short.** One spare Python process waits with the SDK loaded, and each edit uses it up: 0.3 to 0.35 s less on every edit. Expressions are made in C++. Only what the asked frame needs is written and drawn, with the whole scene built beside it. What is left is mostly Python: the script and the compile, spread evenly over the SDK with no function that stands out.

## Where the time goes

**On the Mac mini (Apple M2 Pro),** the nearest we have to the owner's machine: save to correct picture, one 1080p frame, the mini to itself, medians of 7 in ms (`perf/c11/edit_preview.py`). "46th" is 9130c9071, "47th" that landing's tree with #819, "48th" 154f93ee9, "50th" 4b3ac101a:

| Scene | 46th | 47th | 48th | **50th** | 50th, a fresh Python instead | script | compile | build | frame |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| expr_surface | 95 | 78 | 67 | **80** | 258 | 19 | 12 | 2 | 10 |
| vertex_form | 124 | 85 | 71 | **90** | 267 | 33 | 14 | 4 | 8 |
| live_tangent | 129 | 102 | 87 | **105** | 278 | 49 | 16 | 3 | 6 |
| illustration | 182 | 133 | 114 | **145** | 317 | 46 | 19 | 14 | 33 |
| classroom (3D) | 166 | 161 | 116 | **135** | 318 | 76 | 7 | 10 | 12 |
| recap | 168 | 149 | 129 | **111** | 290 | 54 | 21 | 4 | 4 |
| formula | 208 | 204 | 140 | **144** | 316 | 82 | 23 | 3 | 7 |
| 10,000 shapes | 437 | 288 | 266 | **350** | 527 | 78 | 61 | 54 | 126 |
| fourier, by a new author | | | | **166** | 344 | 141 | 20 | 3 | 10 |
| vector_spaces, by a new author | | | | **222** | 419 | 128 | 42 | 29 | 17 |
| kirchhoff (3D), by a new author | | | | **248** | 429 | 164 | 72 | 11 | 18 |

- **The 50th is slower than the 48th** in most rows. The compile of recap and formula is half of what it was (what comes after the frame is left out). But nearly every script takes 7 to 20 ms longer, a run in a fresh Python 18 to 61, and flat scenes with many shapes take twice as long to draw. Of the script, one part was a fault of ours: since the 47th the ready process threw away the modules of the run that it had loaded. #1050 mends that. Of the drawing, the frame loop, which draws there since the 50th, worked out one frame's tiles on one processor: 37 ms for illustration and 165 for the 10,000 shapes on a build machine, 9 and 23 on ten. #1056 gives an edit's frame all of them: on the mini, the picture in the daemon takes 13 ms in place of 38 for illustration and 26 in place of 95 for the 10,000 shapes, less than the old renderer's 26 and 63. The mini may have been slower that day too.
- **What is left is Python:** the script, a third to over half of every row, and the compile of the lesson scenes. Building the package and drawing the frame are 7 to 15 ms together on most. Of the Classroom's script most is its own reading of 4.5 MB of JSON.
- About 20 ms belong to none of the four. About 12 of them are the hand-over from the save to the script's first line, traced on the mini: half of it is starting the command, 3 to 6 the ready process's copy, 2 the keeper's look at the files. At most 4 or 5 of those could go, for more parts to go wrong, so they stay.
- In the 48th the contact sheet was there 65 to 95 ms after the picture (illustration 185, the shapes 230).
- A film of eleven shots (11 minutes) builds in 0.68 s, its sheet in 0.92 and one frame of it in 0.69; the shots one by one take 3.0 s.
- **The machine matters.** The L4 host's processor (Xeon, 2.2 GHz) runs this Python about 2.5 times slower than palladion-cpu's (EPYC 9B45), so its figures can't be read as the owner's; the Mac's are the ones to judge by.
- **Heavy scripts are another matter.** Four of thirteen shots by new authors computed for 17 to 80 s in their own NumPy. `@P.cached` and the smaller costs of large arrays (`c12/script-time`) are for those; no step here helps them.

**Shots as agents write them** are what the goal is for, so they are timed too: 79 shots that agents wrote for C3's comparison of ways to write shapes, each at two fifths of its length. On `palladion-l4`, whose processor runs this Python at about half the Mac's speed, medians in ms (the 51st's line, 1080p, a ready process; `edit_preview.py --folder`):

| | shots | picture | script | compile | build | frame | under 0.1 s |
|---|---:|---:|---:|---:|---:|---:|---:|
| up to 10 s long | 38 | **78** | 43 | 14 | 2 | 9 | 25 |
| 11 to 120 s | 41 | **251** | 183 | 52 | 8 | 10 | 1 |

The same lesson-length shots **on the Mac mini** (M2 Pro, the mini to itself, the 52nd's line at 433cf2562a; the 41 of 43 that have a colour to change; medians):

| | picture | script | compile | build | frame | under 0.1 s |
|---|---:|---:|---:|---:|---:|---:|
| `palladion preview`, a ready process | **131** | 70 | 28 | 4 | 7 | 10 |
| a fresh Python instead | 394 | 228 | 35 | 4 | 12 | 0 |

- Half of them lie between 100 and 160 ms, the slowest takes 615. The script is the half that is left, and no single cost in it stands out.
- From the 52nd to the 54th these shots became some 8% slower (17 of them by turns on one build machine, the least of eight runs each, script and compile together, median 114, 120 and 122 ms). A shot's own work makes 5% more Python calls. What grew most is the import, 562 to 640 modules, which a ready process has done before the save and `python3 scene.py` has not.
- *Classroom* took 403 ms there, where the 50th had 135: its copy for the one frame was stopped after a second, and the picture was the whole build's. Since the 54th such a copy is waited for. In the 55th it takes 452, of which 235 are the drawing.
- On the L4 the slowest are two: 1,652 ms, of which 1,397 are its script, and 1,225 with a thousand bands over each other, which take 528 to draw.
- **#1074** (some twenty small savings, no package changed): the script of 43 of these lessons 82.6 → 72.3 ms on palladion-cpu, a mean ratio of 0.886.
- **An edit that moves the lines** costs more than one that changes a colour, since what is kept by its place in the file is not found again. The lessons' scripts on palladion-cpu, before and with #1050, means in ms: 96 → 87 where the lines stay, 123 → 82 where they move. `edit_preview.py --moved` times every scene that way.

**Cinematic shots.** 26 of them: 13 from `examples/`, 13 by new authors (`perf/c11/unseen`). The script, then the whole compile, in ms in a ready process, on fast build machines that others also used, so read them as about right: in the 53rd, then with the savings of step 5's last entry.

| | script | compile | what is left of the script |
|---|---:|---:|---|
| open_sea | 2284 → **465** | 1098 → **120** | the SDK |
| before_play | 1169 → **593** | 94 → **71** | half the author's own NumPy |
| reading_room_2 | 828 → **539** | 195 → **141** | the SDK |
| container_port | 35,300 | 11,530 → **491** | the author's own NumPy |
| reading_room, saddle | 6700, 8200 | 435, 427 | the author's own NumPy |
| diorama, down_landscape | 1200, 990 | 91, 245 | 200 to 370 are SciPy's import |
| the other 18, medians | 62 | 28 | |

- **The author's own arithmetic is most of the slowest ones.** `@P.cached` takes it away from the second edit on, and the run names the functions worth it.
- **SciPy is loaded ahead** where the last run used it (step 5): the script of down_landscape 790 → 520 ms. No other of the 26 imports it, but the light painted on characters does.

The whole wait, from the save to the picture, on a quiet L4 host in the 53rd (4dbc43495, 1080p, one colour changed at each save, medians of 4 in ms; its processor runs Python at about half the Mac's speed). "Bake" is part of the build: the light that surfaces send on, traced anew because a colour of the scene changed.

| | picture | script | compile | build | of it bake | frame |
|---|---:|---:|---:|---:|---:|---:|
| saddle | 14,619 | 13,043 | 648 | 437 | 11 | 405 |
| reading_room | 12,228 | 11,365 | 887 | 463 | 3 | 121 |
| before_play | 9,085 | 1,632 | 127 | 6,624 | **6,379** | 678 |
| open_sea | 6,671 | 3,787 | 1,720 | 684 | 326 | 423 |
| down_landscape | 5,781 | 1,884 | 612 | 2,675 | **2,131** | 527 |
| saddle, again | 4,153 | 1,609 | 70 | 2,133 | **2,093** | 325 |
| hub_gear, again | 3,388 | 978 | 353 | 1,609 | **1,485** | 403 |
| diorama | 2,642 | 2,192 | 148 | 97 | 74 | 186 |
| container_port, again | 2,064 | 1,055 | 99 | 574 | 469 | 324 |
| reading_room, again | 1,969 | 1,135 | 321 | 192 | 3 | 262 |
| the other 15, medians | 463 | 60 | 53 | 38 | 23 | 169 |

- The order of size is the scripts, then the bake, then the frame, 150 to 680 ms where a lesson's is 10. 3d-light takes the bake for the one frame alone, and leaves out what a colour doesn't change (the 55th).
- **On an L4 most of a frame's time is the card waking up.** After a pause of seconds its clock is low, and the same passes take 150 to 360 ms where they take 4 to 19 at full speed. So the column "frame" says little about the work, and nothing about the owner's machine, whose figures are below.
- **What a large scene's frame asked for twice is kept now** (#1184, the 55th): the pipelines of its own shaders and lights, the package's file that the daemon had just written and read back whole, and a count over all that changes for each stretch of light. The daemon's whole request on a shared L4, old and new by turns, medians in ms: hub_gear 158 → 94, container_port 219 → 124, reading_room 479 → 334, saddle 397 → 320; no difference above the noise for classroom, gearbox and lens_aperture.
- **Later films by agents mark their slow functions themselves.** Of the eleven that run of the wide set (`perf/c11/wide/1`), ten use `@P.cached`. The script of a later run takes 0.02 to 1.8 s where the first took up to 42, in all but one (`drawn_and_strange`, 5.3 s, three functions that the run names). So keeping every slow function without a mark, which would have to trust more than it can see, would gain little: still set aside.
- A new daemon's first look at such a shot takes 1 to 26 s, most of it the script and functions that `@P.cached` keeps afterwards.

**In the 55th's line the light is what most cinematic films wait for** (the 54th at fc814012c1 with #1169 and #1184; an L4 of the pool with other jobs beside it, 1080p, one colour changed at each save, medians of four in ms):

| | picture | script | compile | build | of it light | frame |
|---|---:|---:|---:|---:|---:|---:|
| buildings and cities | 54,996 | 52,662 | 285 | 1,439 | 1,165 | 526 |
| container_port, again | 16,992 | 1,341 | 116 | 15,386 | **15,311** | 303 |
| food | 16,511 | 4,546 | 648 | 11,055 | **10,688** | 176 |
| music | 11,551 | 944 | 155 | 10,025 | **9,120** | 353 |
| life and the body | 10,279 | 919 | 460 | 8,355 | **7,883** | 409 |
| before_play | 7,133 | 1,029 | 135 | 5,714 | **5,629** | 291 |
| mathematics in space | 6,929 | 2,373 | 287 | 4,140 | **3,808** | 116 |
| reading_room, again | 6,896 | 779 | 308 | 5,428 | **5,270** | 428 |
| medicine | 6,846 | 1,001 | 647 | 4,749 | **3,985** | 329 |
| hub_gear, again | 6,696 | 1,586 | 433 | 4,218 | **3,993** | 358 |
| saddle, again | 3,578 | 1,594 | 66 | 1,423 | 1,334 | 378 |
| language and letters | 3,310 | 556 | 194 | 2,070 | 1,872 | 390 |
| animals and people | 3,278 | 2,566 | 255 | 349 | 90 | 60 |
| after_rain | 2,111 | 477 | 58 | 1,337 | 1,300 | 184 |
| hub_gear | 1,614 | 907 | 252 | 154 | 83 | 137 |
| lens_aperture | 1,398 | 343 | 342 | 428 | 394 | 269 |
| history | 1,091 | 708 | 56 | 72 | 22 | 267 |
| earth and weather | 301 | 39 | 28 | 31 | 0 | 192 |
| noon | 173 | 45 | 31 | 8 | 0 | 79 |

- container_port's light took 0.6 s earlier in the 54th, when the measured light didn't ask the surfaces' shaders yet. 3d-light's mend (230c46c336, for the 54th) finds the kept light again where an edit doesn't touch it: a changed background there 10.8 → 0.27 s on a shared build machine. A colour of something that stands in the light still has it all measured again, 6.4 s for this film.
- *Buildings and cities* computes its statue anew because the colour that was changed is used inside the kept function. An edit elsewhere takes its script 0.2 s.
- *Drawn and strange* was left out: its preview failed there, since the small picture that the exposure is measured in met more sizes that were too small than it has tries. As old as the 53rd, mended by #1240 (the 55th).

**The same on the Mac mini** (M2 Pro, the mini to itself, the 55th as it is on main, 1080p, one colour changed at each save, medians of three in ms, of two for *buildings and cities*):

| | picture | script | compile | build | of it light | frame |
|---|---:|---:|---:|---:|---:|---:|
| buildings and cities | 21,495 | 19,901 | 81 | 918 | 735 | 554 |
| drawn and strange | 8,800 | 3,007 | 228 | 2,491 | 2,443 | 3,036 |
| food | 4,778 | 1,416 | 204 | 2,522 | 2,205 | 554 |
| before_play | 4,378 | 340 | 255 | 3,062 | 2,988 | 614 |
| reading_room, again | 3,833 | 266 | 2,105 | 248 | 116 | 1,184 |
| mathematics in space | 3,170 | 954 | 135 | 1,369 | 1,136 | 663 |
| container_port, again | 1,856 | 326 | 33 | 1,125 | 1,059 | 384 |
| life and the body | 1,841 | 234 | 113 | 501 | 274 | 966 |
| saddle, again | 1,815 | 597 | 31 | 857 | 806 | 316 |
| diorama | 1,458 | 802 | 64 | 76 | 43 | 473 |
| animals and people | 1,165 | 817 | 71 | 182 | 23 | 58 |
| church_window | 859 | 30 | 21 | 570 | 568 | 217 |
| gearbox | 711 | 52 | 35 | 32 | 15 | 557 |
| language and letters | 710 | 195 | 44 | 275 | 146 | 134 |
| lens_aperture | 653 | 95 | 72 | 33 | 15 | 443 |
| after_rain | 635 | 172 | 20 | 83 | 49 | 330 |
| hub_gear | 586 | 193 | 86 | 67 | 25 | 197 |
| history | 485 | 290 | 21 | 37 | 9 | 104 |
| classroom | 452 | 133 | 29 | 23 | 12 | 235 |
| orbits | 444 | 176 | 37 | 62 | 0 | 134 |
| noon | 396 | 47 | 25 | 5 | 2 | 282 |

- **The Mac's own cost is the drawing:** it is the largest part in 8 of the 21 films, 0.2 to 1 s in most. Building is the largest in 7, the script in 5, the compile in one.
- **Films that a Mac couldn't preview in this run.** *Medicine* and *music* gave no picture, and the run of *buildings and cities* ended as failed after its picture: a mesh's structure for rays was larger than when it was measured (`mesh_rays`). Mended on main since (#1283, 30 December): such a structure stays as it is built. *Earth and weather* is refused by name, since its shader may take more time than a Mac's GPU is given.
- *Drawn and strange:* the copy that draws the one frame crashed in Apple's LAPACK, which can't be used in a copied process once its parent has used it. The whole build then drew the picture, so only time was lost.

**What authors ask for is mostly not `--at`.** Of 202 runs that agents started to look at shots of theirs (23 to 26 December, counted in their transcripts), 93 asked for `--strip A-B`, mostly with `--lint`, 40 for `--at`, 39 for `--storyboard` and 5 for a sheet alone. Only 18 went through `palladion preview`, all of them `--at`; the others were `python3 scene.py`. And an agent sees nothing before the command ends. So these are the waits that count next. Eight lesson-length shots on a quiet L4 host (the 51st's line, medians of 3, then of the eight, start of the command to its end, in ms):

| | `python3 scene.py` | `palladion preview` |
|---|---:|---:|
| `--at`, no sheet | | 336 |
| `--at` and the contact sheet | | 351 |
| `--strip A-B --lint` | 991 | **452** |
| `--rehearse --storyboard --strict` | 1,061 | **536** |

- `palladion preview` takes every one of these flags, at half the wait, and since the 53rd the guide and the unseen shots' brief say so. The brief itself had named `python3 scene.py` for strips.
- *Done* (#1099, the 53rd): lint, 40 to 190 ms, runs beside the pictures, which need the device while it needs none; `--storyboard --strict` lints a package once, not twice; the comments that accept a finding are found without looking up every loaded module's file. The same shots on the 52nd's line without #1050 and #1074, on a busier host, by edits that move every line: `--strip --lint` 549 → 471 ms, `--storyboard --strict` 657 → 496, a sheet with lint 522 → 459. The same files to the byte.
- *A trap for whoever times this:* an edit that only adds a comment at the end leaves the package as it was, and the daemon answers from what it kept. The first run of these figures did that and said 405 and 438.
- *What is left* is the script and the whole compile. In 43 lessons on the 52nd's state the script is 57% of the Python time and the whole compile 43%; no function of either has more than 1.5% to itself, and the largest single subject is the reading of boxes, a quarter of the script with all that it calls.

**On Linux the frame loop draws the previews,** without exception. The two renderers by turns on a quiet L4 host (the 49th's line at 76ce51ffe, 1080p, medians in ms, a ready process; its processor is much slower than the Mac's):

| Scene | picture: present | picture: loop | with its contact sheet: present | loop |
|---|---:|---:|---:|---:|
| expr_surface | 89 | **78** | 337 | **151** |
| vertex_form | 124 | 125 | 266 | **210** |
| live_tangent | 164 | 166 | 301 | **246** |
| illustration | 232 | **220** | 647 | **349** |
| classroom (3D) | 299 | **289** | 513 | **370** |
| recap | 289 | 290 | 504 | **467** |
| formula | 447 | 447 | 627 | **564** |
| 10,000 shapes | 669 | **603** | 1192 | **673** |

- A new daemon's very first picture is the one place where the loop is slower, by 20 to 45 ms of 750 to 1,200; the sheet behind it is there sooner all the same.
- **The first picture after a new build of ours** is a row of its own, for it is not an edit's: the daemon first compiles its GPU programs. On an L4 it took up to 40 s, and about 150 s of two processors went on beside the first films. With #1047 (incremental-animation) a new daemon has them in 2 s, but for the first time on a machine, with a driver or with changed programs. Next there: only the programs the open film asks for, about 125 of 596.
- On a Mac a scene under 20 or more see-through 3D layers stays with the present renderer, for its picture too (#886).

## The steps

**1. A spare process.** After the first `palladion preview`, one Python process waits with the SDK imported and nothing built in it. An edit turns it into an ordinary run of the script, and the next spare starts when that run ends. So every build still has a process of its own. `python3 scene.py` stays as it is.
- *Saves* about 310 ms on every scene.
- *Parts:* `python/palladion/runner/spare.py` is the waiting Python. Its parent is a small native process, the keeper (`cpp/daemon/cli/src/preview.h`, 5 MB), which starts it, hands it the script, and gives the command the run's exit status. It is outside `palladiond`, so a daemon that dies takes no script with it, and it leaves with the daemon. `palladiond` itself did not change.
- *When the run is a fresh one instead:* there is no spare yet, or it is in use; a file it loaded has changed; the caller's Python, limits or start-up environment are not the spare's. A script whose import path leads to another copy of a loaded module, or to another checkout's SDK, gets that one, from disk.
- *Shown on Linux and macOS:* all 18 supported examples and about 30 small scripts give the same package, exit status, stdout and stderr as `python3 scene.py`; the scripts fail in eight ways, forget an import, read their standard input, or die by a signal (`test_preview.py`). The spare is as fast as forking a ready process, which I tried first.
- *Costs:* the next spare takes about 0.2 s to be ready (palladion-cpu), so a second edit within that time, or a second build at once, pays part or all of the old start.
- `report.json` says which process built the scene, and how long the script itself took.
- *SciPy comes ready as well, where the last run used it:* importing it takes 0.1 to 0.6 s, and most scripts need none, so a run leaves the names of the SciPy packages it used in a file beside the keeper's socket, and the next spare loads those. It costs 20 to 60 MB more while such a script is worked on. A script that forgets an import still fails: a package that wasn't asked for isn't given with another, but for what SciPy itself would load on first use. A run that failed only adds names, so one mistake in the script doesn't lose them.

**2. Expression nodes in C++** (#653). The class, its arithmetic and its intern table, with the same code in Python where there is no build. A build makes hundreds of thousands of them.
- *Measured on the L4, a private branch:* recap 885 → 639 ms, formula 776 → 690, vertex_form 216 → 172, live_tangent 226 → 197; the others stay as they are. Same graphs, same packages.
- *Smaller repeated work goes with it* (#666 took a third of recap's Python calls). Compiling the present Python through Cython was tried: 9–15%, because the cost is in how the data is held.

**3. Write only what the asked frame needs** (#723). `--at` wants one frame. The compile decides everything over the whole timeline, as always; then it traces, writes, builds and draws only the nodes and clips that frame reaches (`Scene.to_wire(at=...)`, `python/palladion/timeline/oneframe.py`).
- *What a frame reaches* follows the evaluator's own rule (`ClipGraph::in_force`), (`python/palladion/core/reach.py`) backwards from what shows at the frame: the clip that runs there or the last one that holds, what it starts from, and every read at the instant it is taken. What depends on every frame before it (an updater's steps, a spring, a trail, a layout with poses) is taken whole. So no scene is left out for what it uses.
- *Shown:* 936 of 936 frames of 39 scenes (24 each) have the whole package's `frame_key`, a hash of the values drawn, as have all 100,017 frames asked of the test suite's scenes on the 48th (`timeline/tests/oneframe_plugin.py`, to be run again when the compile changes). New authors' scenes found one case that ours had not, a 3D surface's function named by its scene's numbering (#867); 858 frames of 24 of their files are right since. The whole wire is the same bytes before and after.
- *Quiet L4, 1080p, script + compile + build + frame without the command's own 10 ms or so, medians of 7, in ms:* recap at 8 s 602 → 352 and at 20 s 604 → 373, formula at 12 s 639 → 518 and at 30 s 645 → 535, linearity 512 → 371, thin_film 812 → 677; vertex_form (135) and live_tangent (159) stay as they are, since nearly all of such a short scene is on screen: their script takes 55 and 79, the compile 34 and 41, the package 17 and 13, the frame 28 and 26. In C11's 11-minute film the compile still takes 1.8 of 2.1 s, since it decides over the whole film (palladion-cpu, not a quiet timing). Build and frame together are now 40 to 60 ms in the lesson scenes, whatever the scene's length.
- *A copy of the process does it* (`fork`, `runner/first.py`), beside the whole build. An author's functions run while a scene is written, so doing both in one process spent what a script gives once: its random draws, a recorded bake, the edits it is warned of. This way the whole build is the one without `--at`, to the byte and to the last warning, each process still builds once, and neither waits for the other. A script with threads of its own is not copied.
- *The whole build says whether it was the frame*, by the render key. The same key: the picture stands. Another: it is drawn again in its place, the run says so, and `report.json` has it as our fault (`first_frame.same`). A copy that fails, dies or hangs leaves the picture to the whole build, and the report says why (`first_frame.none`). One that has handed its scene to the daemon is waited for, up to a minute: until the 54th it was stopped after a second, and the whole build began the same picture again.
- *The light that surfaces send on follows the whole film.* It is measured at moments chosen by all that moves, and more coarsely where something moves. So where a scene's surfaces send light on, its bodies, lamps and camera are written with every change of theirs (`Reached.light`). Without that a shot that had come to rest by the frame was measured as one that keeps still: another light by less than a code of 255, so another key, and all of it measured and drawn twice.
- *Done, what comes after the frame is left out as well* (#952, the 50th landing). `timeline/later.py` goes through the timeline with the earliest moment each item can start, without solving it, and takes out what can't start by the frame's end; where that can't be told without the rest, nothing is taken out. The one-frame compile on palladion-cpu, whole timeline → without the later part, in ms: recap at 15 s 104 → 47, formula at 20 s 100 → 54, fourier 70 → 41, kirchhoff 110 → 56, vector_spaces 118 → 83. The nearer to the end the frame is, the less it saves: over 46 scenes a median of 18 ms at the first frames, 8 in the middle, 0 near the end.
  - I had set this aside, because about 4 pictures in 100 then have another key than the whole scene's (24 of 658 now, in eight scenes: an object that a later play takes apart is drawn in parts all along, a camera moves later). The whole build finds each and draws it again, and the script's kept answers note that moment, so its next 20 runs ask for the whole timeline there and their first picture is right.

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
- *Done, a scene's objects are made in less time* (#851): a constructor sets paint, points and transform at once where nobody has seen the object, and an `add` costs what it adds and not what the scene holds. Script time on palladion-cpu: standing_wave 165 → 35 ms, physics 164 → 44, formula 99 → 52, illustration 25 → 18.5; 10,000 shapes in a `VGroup` 15.8 → 1.2 s, 10,000 times `scene.add` 232 → 1.2 s.
- *Done, one frame's compile keeps its answers* (#851): the timing is solved again only if its table changed, the scene list keeps what an edit doesn't touch, and checks that can only refuse are left to the whole compile. 12 to 20% less for a lesson scene, 38% for the eleven-minute one. What is left there is spread thin: of recap's 60 ms the hand-over between plays takes 20, writing them 16, presence 7, what the frame reaches 6.
- *Done, an edited package is opened once* (#809): the daemon keeps the packages it built or checked last, and a new one's evaluator is prepared while its file is written. Opening one for a frame went from 16.4 to 1.5 ms for Classroom and from 115 to 0.5 for recap.
- *Done, the heavy steps of cinematic shots:* a formula surface's points are worked out all at once, where each of 81 was worked out by itself. A clear sky and a sea are kept between runs, by all that they follow from (`results.by_content`). An outline's curves are cut up in one pass, and three of its steps over single points are in C++ beside the same steps in Python. The arrays of a mesh can't be written to, so a compile and a copy share them. 148 scenes, all we have that build, give the same packages to the byte, computed and read back.
- *Set aside: the whole core in C++.* Moving only the property, point and placement classes saves about 25% of Python time at best (they hold 41% of the script and 18% of the compile), under the 30% I had set as the least worth a second implementation. A port that pays is the whole core. That is 126,000 lines of Python now (26 December), with 85,000 added and 34,000 taken out in the last week alone, so it would be out of date before it was done; C3 advises against it too. It comes back when the compile has settled. What can move before then is the end of it, where the input can be frozen and the output compared byte for byte.
- *Tried and dropped:* Python 3.14 and 3.15, with and without the JIT (within 5% of 3.12); the unchanged SDK through Cython (9 to 15%). A process kept warm by earlier builds, which the rule above forbids, would gain 14% at most, and only when it had built the same scene before: a further reason to leave the rule alone.

**The frame before the script has ended** (#948, the 50th landing). After each play the scene adds up the least its plays can last. Once that passes `--at`, a copy of the process builds and draws the frame of the plays so far, while the script goes on (`runner/early.py`). The whole build is as it was and says by the render key whether that was the frame.
- *For shots as agents write them* who had only the guide, save to picture on `palladion-l4` in ms, two rounds of seven: fourier at 20 s 544, 560 → 355, 372; vector_spaces at 23 s 714, 924 → 479, 499; kirchhoff at 23 s 660, 674 → 476, 491. `perf/c11/edit_preview.py` times these three as well now.
- *It does nothing for* a scene that sets `scene.timeline` itself (`formula`, `recap`), since no play says how far the script is. It is left out for `--scene` and `--rehearse`, a second scene made before the first play, and a play whose length depends on what comes later.

**A film's frame** (#959, the 50th landing). `--at` on a film used to wait for every scene's run, since only then is it known what the film shows at that moment. Now the lengths of the scenes' last runs say which scene it most likely is; that one goes first and draws the film's picture inside its own run, beside the others. When the film is known the right frame is asked for all the same, so only time depends on the guess.
- *Save to picture on a busy build machine with the software renderer, in ms:* eleven lesson scenes, a file each, 1,040 to 1,310 → 230 to 375; four scenes in one script 730 to 850 → 420 to 540.
- *On the Mac mini, in ms, medians of 8:* the eleven lesson scenes 612 → 210, the film of cats 432 → 279.
- *The old way still:* a first run, a frame inside a dissolve or a fade, and a film whose shots don't fit.

**An edit beside a running master** (#819). `palladiond` ran one job at a time, so an edit waited for whole stretches of a master's video. Now what needs no GPU (measuring, building, checking) runs beside the drawing, a master lets an edit's frame go first, and once masters have been held up for 10 s in all they get as long a turn.
- *Quiet L4, 1080p, save to picture:* 0.42 to 0.85 s beside any master measured, with one author or two; before, 2.2 to 34 s. The eleven-minute film's master takes 16.3 s beside two authors and 14.2 alone; before, over 124 and 21. (benchmark-evidence-audit, `perf/c11/edit_during_master.py`)
- *Limit:* while several authors keep the device busy without a gap, a master gets about one chunk each 10 s.

**6. Building at the save,** before the command arrives. In the little data we have, 72 of 85 agent runs edited and ran in one command, so it would help few of them; it helps a person with an editor open. **Not now**; the other steps do not change if we add it. It would show a picture only if the script, its imports and its assets still match what was built, cancel a build when a newer save arrives, and let a running export go first (palladion-e4 has agreed the interface).

## Measured and dropped

- **A compile that remembers each animation's result.** At the most it skips 407 of recap's 621 ms, 190 for a text edit, about 120 of formula's 292, and none of the script; finding what is unchanged costs extra. Step 3 skips more, and has no memory that could be out of date.
- **Building in sections,** one per cue or play. It skips most of the compile and none of the setup every section shares (308 of formula's 312 ms), and the author has to write the scene that way. It waits until a long scene needs it.
- **The daemon keeping what is unchanged,** as a step of its own: with step 3 the package is small.
- **A smaller first picture** (960x540). It saves 15–30 ms (70 on the 10,000 shapes). Keep it as the existing `--size`, not the default.
- **Waking the GPU at the save,** while the script still runs. An L4 that has nothing to do lets its clock fall within two seconds, and the picture is then drawn at the low one. Keeping it busy from the save on didn't bring the picture forward on the L4. On the Mac a pause costs little: after 12 s without an edit the picture comes 13 ms later than after 1 s for expr_surface and no later for live_tangent (medians of 4, the mini quiet), and asking macOS for its fastest processors on every thread changes nothing.

## When the work goes on

In this order, each with what it is expected to give:

1. **The light that surfaces send on, for one frame** (3d-light's): half or more of the wait in ten of the nineteen films above, 1 to 15 s. An edit of a colour should measure only what that colour changes. The build for the one frame and the whole build beside it also work out the same light twice; one could wait for the other's answer.
2. **The drawing on a Mac,** 0.2 to 1 s of an edit in most films, more than half of it in gearbox, noon and lens_aperture. Where it goes there hasn't been looked at; on an L4 the card's low clock hides it.
3. **A colour inside a kept function.** The run could say that the function's result is lost to a colour it only multiplies in, or the guide could tell authors to put colours outside.
4. **What a large scene's frame still does by itself:** opening it takes 120 to 170 ms for saddle and reading_room (`Varies::index_presence`, `AroundTimes::place_keys`), and writing its package 95 to 140 ms before the build answers, which could follow the answer.
5. **A lesson's script:** placed texts and equations that keep their boxes until something writes to them (a seventh of the script), then the state after each play (a ninth).
6. *On the Mac alone:* the copy for the one frame should do its linear algebra on one thread, so that it doesn't crash where the script has used LAPACK; and why reading_room's compile takes 2.1 s there, where an L4's host needs 0.3.
