# A film as a list of shots

> **Status:** approved by the owner on 2026-12-22 ("Yes, build it"): a long video may be written as a list of shots that the engine joins, one long scene stays allowed, and a cross-fade between two shots needs one scene at first. Built: `P.Film` and all that a film's script makes, the film file, its sound and music, and the master as one job of the frame loop (`C7`'s plan, `D15`).

**The proposal.** A film is a list of scenes joined by the engine. Each shot is a scene script of its own, built in its own clean process into its own package. The film's file names them in order and says where each is cut. One long scene keeps working as it does today.

**Why.** Today a film is one scene, so everything in it costs what the whole film holds. C11 joined eleven of the library's shots into one scene of 11.3 minutes ([`film.md`](https://github.com/SSFSKIM/Palladion/blob/c11/film/perf/c11/film.md)). Next to the same shots as scenes of their own:

| | one scene | a list of shots |
|---|---:|---:|
| After an edit to one shot: script, compile and package | 3.7 s | **0.25 s** (median shot; 0.14 to 0.61) |
| The whole film from nothing: the same three, 16 cores | 3.7 s | **0.8 s** |
| **The finished 1080p file after an edit to one shot** (4K) | 49 s (50) | **4.5 s** (5.3), and the join and the sound |
| The finished 1080p file from nothing (4K) | 229 s (266) | 82 s (111) one shot after another, and the same |
| Describing its 20,271 frames, today's evaluator | 114 s | **8 s** |
| The same, C12's | 35 s | **3.5 s** |
| Frames encoded again when the first shot gets ten frames longer | 1,186 | about the ten, and the rest of their part (not measured) |

The first two rows are from `palladion-cpu` (2026-12-22, a clean process each, medians of 5, no frame drawn, not a booked quiet machine). The finished files are benchmark-evidence-audit's, by today's renderer on `palladion-l4` (`28cb0639a`, one take each, medians over the shots edited; `perf/c11/film-files.json` on #726). Two things bound them. The shots alone were silent and not joined: here the join takes 1.2 s and the sound 8.6, which is kept when an edit doesn't touch it. And that tree lacks #693, #727, #735 and #737, which make the one scene cheaper: it says what one scene costs today, not what a list will still save after them. The others are C11's. What a list costs grows with the shot that is edited; what one scene costs grows with the film. No speed-up of the compile changes that. The sound is then the slowest part of an edit that changes a shot's words or length: loudness is measured over the whole film, so C7 mixes and encodes all of it again. Measuring each shot once, and encoding beside the mix, is C7's to do later.

**The owner's own lessons are made this way already.** Of the 337 in the reference set, 329 name their scenes `S01_…`, `S02_…`: a median of 13 a lesson, up to 39, sharing a `style.py`, each with its own narration files, rendered one by one and joined with plain cuts (`assemble_video.py` copies the streams and refuses a scene at another size or rate). Palladion is the one that asks for a single scene.

## How an author writes it

```python
import palladion as P

film = P.Film(
    P.Shot("shots/01_question.py"),
    P.Shot("shots/02_area.py", until=41.5),        # its picture ends here; its last sentence runs on
    P.Shot("shots/03_formula.py", picture_from=0.8),  # its first sentence starts under the shot before
)

if __name__ == "__main__":
    P.run(film)
```

- **A shot is an ordinary scene script.** `python3 shots/02_area.py` and `palladion preview shots/02_area.py --at 12` work as now. That is the edit loop: an author changes and previews the shot, and the film isn't involved.
- **The film's script imports no shot.** The runner builds each one in a clean process of its own, several at a time, so the rule holds that no process that has built a scene builds another.
- **Every shot is built each time the film is,** in a process of its own, so nothing in a finished film can be out of date. The frame cache and the encoded parts already keep what is dear, by what a frame shows. The video doesn't wait for all of them: see *The video begins early* below.
- **Several scenes in one file** are a film too, since most of the lessons keep all of theirs in one `scenes.py`. A scene there is a function that returns it, or a class of Manim's form, and `P.Film(question, staircase, P.Shot(formula, until=41.5))` lists them. `python3 lesson.py --scene formula` is that scene's own edit loop. *Step 1, exactly* has the rest.
- **One rate, size and preset for the film.** A shot at another rate is an error that names it.

## What has to be settled

**1. Who joins them: the frame loop's source, in one job.** The loop knows positions and not packages: a source that holds several opened packages and maps a position to a package and its frame needs no change in the loop's core (palladion-e4, read against `PackageSource` at 307b32854). The GPU and the encoder then never stop at a cut; opening and closing an encoder at each one costs 12 to 25% of a short 1080p film. Every shot's first frame starts a part, unless the shot is under two seconds, so a shot that moves is encoded again nowhere; C7's plan of the parts is kept per shot. The source opens the next package while the last frames of this one are drawn and closes those behind it, so a film of 39 shots holds a few open. The first frames after a cut into a much denser shot may be drawn twice, as they may be inside one scene, because the loop's buffers have the size the shot before needed. The film itself is a small file: the packages' hashes in order, the cut points, and the film's own sound; a part names its package and its range, so that shots can later render on several machines. With the packages and their blobs it renders on a machine without Python, as a single package does. The film file is a contract between the builder, the daemon and the render workers: it carries a version, its cut points are whole frames of the film's grid (a shot shows from its first frame up to, not including, its cut), and its shape is agreed in the interface ledger before a second reader is written.

**2. Sound.** Speech, its words and its captions stay in the shot that they time, and are placed from that shot's start. The narration mux runs once over the film, as now, so loudness is one measurement. A cut cuts the picture only: with `until=` a shot's sound runs on under the next, and with `picture_from=` a shot's picture enters at a later moment of its scene, and the sound before it plays under the shot before (not before the film's start: an error). C7's mix places everything at absolute times already, so both are only positions. A generated clip's own sound stops where its picture is cut; only speech runs on. As in one scene, two lines may not overlap. Music belongs to the film, and may be placed at a shot's cue; lowering it under speech is still to be built. A picture that waits for a word of *another* shot isn't offered: those two belong in one scene.

**3. Two shots on screen at once.** A cut needs nothing. A fade through a colour is each shot's own fade. A cross-fade, a wipe, or an object that travels over the cut shows two shots in one frame, and that needs one scene for now. Drawing one frame from two packages is possible later, as a new node over two views; it isn't needed to start. An object may still *seem* to carry over a hard cut, when both scripts place it by the same shared value.

**4. What shots share.** A Python module beside them (`style.py`, a character's builder, a camera's hand-over pose), imported by each. A palette, a font and an asset are values and files, and the daemon already keeps glyphs, fonts and blobs once, by content. An edit to a shared module changes every shot that uses it, and the film's build makes them all at once. A shot can't read what another shot's build found, such as where an object ended: its build would then depend on another, and they could no longer be built side by side.

**5. Time.** Each shot's clock starts at 0, so moving a shot changes none of its frames. In one scene, C11's `physics` drew 1,110 other frames after a move, because its clock rounded differently. To keep it so, nothing in a frame's key may carry the film's time. It doesn't today; a test holds it: one shot at two places in a film has the same keys and the same bytes.

**6. Review.** The contact sheet, the storyboard and lint run a shot at a time and are shown film-wide, a finding naming its shot. The film's own checks are few: rates, overlapping lines, and a cut point past a shot's end.

## Step 1, exactly

**Names** (C3). What an author names is a scene: a path's name is its file's stem, a callable's its `__name__`, and `P.Shot(..., name=)` gives another (`P.Shot(functools.partial(staircase, 4), name="stairs4")`; a lambda or a `partial` without one is refused). Letters, digits, `_` and `-`. Two different scenes of one name are refused. One scene may stand twice in a film: it is built once, and its places are called `question` and `question-2`. A `Scene` object is refused as a shot, since the film's process would have built it.

**`--scene NAME`** makes a film's script be that one scene's script: only its callable is called, and everything named after the script's stem is named `<stem>.<name>` instead (the output directory, the artifacts, the lock directory, the scene in the request manifest). The scene's name is known before its callable runs. `P.Shot("scenes.py", scene="formula")` is `python3 scenes.py --scene formula`. For a shot that is a path, `--scene` runs that file. A film inside a film is refused.

**Building.** `P.run(film)` runs each scene as `python3 <script> [--scene NAME] --out <film's out>/<place> …`, as many at once as there are processors: the package, the diagnostics and the exit status are those of that command. To pay for loading the SDK once and not once a shot, the runs are copies (`fork`) of one process that has loaded the SDK and holds no scene, the same as the ready one of `palladion preview` (`runner/spare.py`). It builds nothing itself and ends with the film's run. Under `palladion preview` the ready process makes it as a copy of itself, before it runs the film's script, so nothing is loaded a second time. Where it can't serve, each shot is a Python of its own. What a shot prints appears under its name.

**What the film's run does with a flag:** `--lint`, `--strict`, `--dump`, `--storyboard`, `--render`, `--rehearse`, `--preset`, `--size`, `--shutter-angle`, `--shutter-steps`, `--no-cache` and `--blob-root` go to every shot. `--sheet` is the film's own sheet, and `--at` a time in the film. `--strip` asks for a shot by name. `--encode` is the film's video, and `--sink` and `--cache-write` go with it: the shots aren't encoded one by one. `--all` is every artifact of the shots but their videos, the film's sheet and its video. The status is the worst of the shots', the pictures' and the video's. When a shot fails, the others are still built, and no film file is left.

**The video,** `<out>/<stem>.mp4`, is what `palladion master <stem>.film.json` makes, with its frame list and its captions beside it. A run that fails leaves an earlier video where it is and says that it is an earlier run's. With `--rehearse` its name is `<stem>.rehearsal.mp4`, as a scene's.

**The video begins early** (`film/ahead.py`). With `--encode`, the scenes that an edit seems to have touched run first. Once they are built, `palladion master --hold` makes the video of their packages and the last ones of the others, which run beside it. The files get their names when every scene has ended well and the film file they give is, to the byte, the one the video was made of. Otherwise the master is stopped, leaving nothing, and the video is made of the right one. So which scenes go first is a guess that only time depends on: a scene is taken for unchanged when no Python file it had loaded, nor the SDK or the engine, is newer than its last run, and one that is a function of the film's file when its own text and that of the functions it names are as they were. What the guess can't see, such as a data file that a script reads, costs a second master and is never a wrong picture. `report.json`'s `ahead` says what went first and whether it was used. The daemon doesn't let a master give way to the scenes that run again (`Hello.no_edit`): nobody waits for their pictures.

*What it gives,* eleven shots, 20,271 frames at 1080p, no sound, one command to the finished file, medians in seconds on an L4 with other sessions' load (8 to 14), the same tree without and with this and the two changes beside it (the end of a run, and the scenes' process from the ready one):

| | `python3 film.py` | `palladion preview film.py` |
|---|---:|---:|
| nothing changed | 3.5 → **2.45** | 2.8 → **2.0** |
| one shot edited (three shots, one take each) | 4.1 → **2.6** | 3.7 → **2.2** |
| a wrong guess: the video is made twice | 5.3 | 3.9 |

What is left is the slowest unchanged shot, which the film still waits for: 1.6 to 1.9 s there, in a process beside ten others.

**Music** is the film's:

```python
formula = P.Shot("shots/03_formula.py")
film = P.Film("shots/01_question.py", formula, "shots/04_end.py", music=[
    P.Music("sounds/theme.mp3", gain_db=-18, fade_in=1, fade_out=2),       # under the whole film
    P.Music("sounds/rise.wav", start=formula.start - .5, end=formula.end, offset=12.5),
])
```

- `start` and `end` are seconds of the film, or a place of a shot in it: `formula.start` and `formula.end`, with seconds added or taken, as with an item of a scene's timeline. Moving or cutting a shot then moves the music with it. Neither given is the whole film. A shot that stands twice is two `P.Shot`s, so that a place means one of them.
- Times go to whole frames by the rule of a cut. `offset`, the seconds into the file, goes to a sample of the mix. A file that is over before its `end` is silent from there, with a warning at `--encode`: give the `end` that is meant. An `offset` past the end of its file is refused there.
- The file follows the rule for every file that a script names (C6): one inside the project is read as it is at each run and put in the blob store; one from outside it has to be in the film's lock directory, by `palladion-materializer import`. So a film with music needs the project's `palladion.json`, as a scene with speech does.
- `gain_db` is its level beside the speech. The film's loudness is set after that, over everything.

**The film file,** `<out>/<stem>.film.json`, is written once every shot is built, and the film's pictures and its video are made from it. The film's run removes an earlier one before it builds a shot. A script that fails before that (an error of its own, a list `P.Film` refuses, a flag that doesn't parse) leaves what the last run made, as a scene's script does: the exit status says so.

```json
{"format": "palladion.film/2",
 "rate": [60, 1],
 "shots": [
  {"name": "02_area", "package": "02_area/02_area.pldn", "package_hash": "<64 hex>", "first": 0, "end": 2490}],
 "passages": [],
 "music": [
  {"name": "theme", "blob": "<64 hex>", "start": 0, "end": 40680, "offset": [0, 1], "gain_db": -18.0, "fade_in": 60, "fade_out": 120}]}
```

- `first` and `end` are frames of the shot's scene: its picture shows `first` up to, not including, `end`. No position is written: a shot starts where those before it end, and *Passages between shots* has what `passages` holds. A shot's clock 0 lies `first` frames before its cut, and its speech is placed from there.
- `package` is relative to the film file; the hash decides which package it is. `name` is the place's, unique in the film. Two places may name one package.
- Music's `start` and `end` are frames of the film, `fade_in` and `fade_out` lengths in frames, `offset` the seconds into the music file at `start`, as a fraction. `music` is always there, and empty for a film without any. A file's second row has `-2` after its name.
- Size, preset and shutter aren't in it: they are a job's options, as for one package.
- A reader refuses a `format` or a field that it doesn't know, by name. The file is made with every build, so nothing is migrated.

**The builder refuses,** naming the shot: a scene at another rate than the first shot's, or of another frame shape; a cut outside the scene, or that leaves no frame; speech that would start before the film. Of music: a start before the film or an end after it, fades longer than what plays, a file that isn't there. The mix checks the same and what only it knows.

**The film's sheet** shows every shot: for `n` shots, `24 // n` pictures of each, at least one and at most six, from the middles of equal parts of what it shows; 24 to a page. A caption has the shot's name and the time in the shot, which is what `--scene` and `--at` take. The daemon's `sheet` job takes several packages for this and knows nothing of films.

## Passages between shots

> **Status, 2026-12-23:** built; the frame loop draws them. Two authors of films asked for it (C10's ten-minute film, an author of the third round): "no fade between scenes of a film". The owner's ruling was "a cross-fade between two shots needs one scene *at first*"; this is what comes after. Each shot is still built by itself, so an edit still builds one shot.

```python
film = P.Film(
    P.FadeThrough("#000", 1),          # first in the list: the film comes up from black
    question,
    P.Dissolve(run_time=.5),           # or P.Dissolve(.5): half a second of both pictures
    growth,
    P.FadeThrough("#000", 1),          # half a second down to black, half a second up
    ending,
    P.FadeThrough("#000", 1),          # last: down to black
)
```

- **A dissolve overlaps its two shots,** as in an editing program. The second starts while the first still has `.5` s to go, both keep moving, and the film is shorter by its length. The second shot's weight in the `k`th of its `n` frames is `k/(n+1)`, so none of them is one shot alone.
- **A fade through a colour doesn't overlap,** and the film's length stays. Its first half lies over the end of the one shot and its second over the start of the other, whatever moves or is said there; of an odd number of frames the first has one more. At the film's start or end all of it lies over the one shot there. Its weights go in equal steps too, and one frame is the colour alone: the last over the one shot (`k/n` of the colour in the `k`th of `n`, then `(m+1-k)/(m+1)` in the `m` over the other), and the first of all where the film opens with it (`(n+1-k)/n`).
- **Speech, music and effects aren't faded by either.** A generated clip's own sound is part of its picture and fades with it (one that begins inside a passage rises over what is left of it, and one that ends inside falls to its end), in a straight line as the picture does. Two clips that sound under one dissolve are therefore about 3 dB quieter together in its middle; an equal-power curve for that case is left for later. A shot's speech is placed from the shot's own start, as at a cut, and plays at its full level under a passage; music goes on. Under a dissolve the speech of two shots may come to lie at one time: that is refused as at a cut, naming the two lines and what moves them (`until=`, `picture_from=`, a shorter dissolve).
- **Where a shot is cut** (`until=`, `picture_from=`) is where its picture ends or starts, its part of the passage included.
- `shot.start` and `shot.end`, where a `Music` may be placed, are where the shot's picture first and last shows. So two shots' overlap under a dissolve.
- **The picture is mixed as the viewer sees it:** both finished frames, in the display's encoded values (sRGB's curve) and not in light, since that is what editing programs do and what a fade through black is expected to look like. The film file's record names the space, so an option can come later. The formula, whose tag is `mix/1`: each picture's display-linear light is encoded with that curve, carried on above white and mirrored below 0; then `a + (b - a) * w`, a colour standing for either picture; then it is decoded. All of it is in floats and nothing is limited or rounded before the output's own dither and rounding, or a slow dissolve would show steps. Each shot is drawn exactly as it is alone. In a finished video, whose frames with 3D in them have motion blur, a flat shot's picture stays sharp beside one with 3D too.
- `--at` in a passage gives the mixed frame, with the time in each shot in its caption, and the film's sheet has the middle of each passage between the two shots' own pictures. `--scene` shows a shot without it.
- **An edit** of one shot draws again the passages it stands in, where a frame of theirs changed, and nothing of the other shot.
- **Refused, by name:** a dissolve at the film's start or end, two passages side by side, a passage as long as a shot's picture or longer, two passages of one shot that would meet, a colour that isn't one, a length of no frame; as the video is made, a dissolve between two shots whose meshes fit the card's memory alone and not together. `P.Dissolve` and `P.FadeThrough` in a `scene.play` are refused too, with what to write there (`P.FadeTransform`, or `P.FadeOut(a), P.FadeIn(b)`).
- **Not offered:** wipes, and an object that travels from one shot into the next. The second is one scene.

**The film file** becomes `palladion.film/2`: it has one more list, `passages`, always there: `{"after": <index of the shot before it, -1 at the start>, "kind": "dissolve", "frames": 15}` or `{"after": 1, "kind": "through", "color": "#000000", "frames": [15, 15]}` (its frames on each side, 0 where no shot is). A shot starts where the one before it ends, less the frames of a dissolve between them.

The engine reads `/2` alone, since the SDK and the engine come from one build.

**A mixed frame's digest** is the hash of a tag for the formula (`mix/1`), both frames' digests or the colour, and the weight as a fraction in lowest terms. The daemon makes it, from what it remembers of the two packages. So a passage is a part of the video of its own: an entry between two shots, whose frames the video's list calls by both shots' names.

**What the daemon is asked** (`jobs.fbs`): one `MixedFrame` for each frame, `{frame, over_frame, weight_num, weight_den, package, over_package, color, over}`, in a chunk's plan, in a chunk, as a picture and as a sheet's cells, beside the list of the packages it names. No `renderer` but the loop's has them.

**For the video:** a shot's plan of parts leaves its passages out, while its sound, captions and overlap check take its whole picture; the shot carries both ranges. A worker (`palladion chunks`) that has a passage's first frame makes it whole and needs both packages.

**Drawing it** is one position of the frame loop, whose graph has a mix at its root (`engine.mix`, `cpp/render/loop/include/palladion/render/loop/mix.h`) and the two shots' pictures under it, each of a context of its own (`cpp/graph/include/palladion/graph/graph.h`): a shot that stands still during the passage is drawn once, and a 3D view that both shots show is one view. `FilmSource` makes it (`cpp/render/source/include/palladion/render/source/film.h`). The present renderer refuses a film with a passage before anything is encoded, naming the passage, the shot and why the loop didn't take it.

**What it costs** on an L4, GPU time a frame (2026-12-23, one step, a shared machine). A fade adds 0.2 to 0.6 ms at 1080p (a 2D shot 0.90 to 1.11, a 3D one 0.82 to 1.40) and 1.4 to 2.4 at 4K (3.37 to 4.76, 4.31 to 6.69).
A dissolve costs its two pictures and a mix: 18.3 ms at 4K for two 3D shots that both move, whose own frames take 17.4 together.

## What it doesn't replace

One long scene must stay fast too: a continuous 3D take, or a lesson whose objects live through many beats, can't be cut into packages. The work on presence (C12's `N1`), on the compile and on chunks goes on.

## The work, in order

1. `P.Film`, the film file, and a runner that builds the shots at once. The film's contact sheet comes first, since it needs nothing of the loop. (edit-preview, with C3 for the names)
2. The source over several packages, and the master through it. (C12's loop, with C7 for the sound and the parts)
3. `perf/c11/film.py` written both ways: every frame of the list has the shot's own key, and the table above is taken again on a quiet machine, with the encode.
4. The authoring guide: one scene for one idea, a film for a sequence of them.

**What would show the idea wrong:** the three `A1` videos turning out to need pictures that run over most of their cuts. The lessons above don't: they have only plain cuts.
