# A film as a list of shots

> **Status:** approved by the owner on 2026-12-22 ("Yes, build it"): a long video may be written as a list of shots that the engine joins, one long scene stays allowed, and a cross-fade between two shots needs one scene at first. The engine's half is built: the film file, its sound, and the master as one job of the frame loop (`C7`'s plan, `D15`).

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
    P.Shot("shots/02_area.py", until=41.5),   # its picture ends here; its last sentence runs on
    P.Shot("shots/03_formula.py"),
    music=P.Music("theme"),
)

if __name__ == "__main__":
    P.run(film)
```

- **A shot is an ordinary scene script.** `python3 shots/02_area.py` and `palladion preview shots/02_area.py --at 12` work as now. That is the edit loop: an author changes and previews the shot, and the film isn't involved.
- **The film's script imports no shot.** The runner builds each one in a clean process of its own, several at a time, so the rule holds that no process that has built a scene builds another.
- **Every shot is built each time the film is.** At 0.8 s there is no reason to remember a package from an earlier run, and so nothing that could be out of date. The frame cache and the encoded parts already keep what is dear, by what a frame shows.
- **Several scenes in one file** are allowed too, since most of the lessons keep all of theirs in one `scenes.py`: `P.Shot("scenes.py", scene="S03_Staircase")`. Each is still built in its own process, and only the asked one is made there. How a script names its scenes is C3's to say.
- **One rate, size and preset for the film.** A shot at another rate is an error that names it.

## What has to be settled

**1. Who joins them: the frame loop's source, in one job.** The loop knows positions and not packages: a source that holds several opened packages and maps a position to a package and its frame needs no change in the loop's core (palladion-e4, read against `PackageSource` at 307b32854). The GPU and the encoder then never stop at a cut; opening and closing an encoder at each one costs 12 to 25% of a short 1080p film. Every shot's first frame starts a part, unless the shot is under two seconds, so a shot that moves is encoded again nowhere; C7's plan of the parts is kept per shot. The source opens the next package while the last frames of this one are drawn and closes those behind it, so a film of 39 shots holds a few open. The first frames after a cut into a much denser shot may be drawn twice, as they may be inside one scene, because the loop's buffers have the size the shot before needed. The film itself is a small file: the packages' hashes in order, the cut points, and the film's own sound; a part names its package and its range, so that shots can later render on several machines. With the packages and their blobs it renders on a machine without Python, as a single package does. The film file is a contract between the builder, the daemon and the render workers: it carries a version, its cut points are whole frames of the film's grid (a shot shows from its first frame up to, not including, its cut), and its shape is agreed in the interface ledger before a second reader is written.

**2. Sound.** Speech, its words and its captions stay in the shot that they time, and are placed from that shot's start. The narration mux runs once over the film, as now, so loudness is one measurement. A cut cuts the picture only: with `until=` a shot's sound runs on under the next, and with `sound_from=` a shot's sound starts before its picture (not before the film's start: an error). C7's mix places everything at absolute times already, so both are only positions. A generated clip's own sound stops where its picture is cut; only speech runs on. As in one scene, two lines may not overlap. Music belongs to the film, and may be placed at a shot's cue; lowering it under speech is still to be built. A picture that waits for a word of *another* shot isn't offered: those two belong in one scene.

**3. Two shots on screen at once.** A cut needs nothing. A fade through a colour is each shot's own fade. A cross-fade, a wipe, or an object that travels over the cut shows two shots in one frame, and that needs one scene for now. Drawing one frame from two packages is possible later, as a new node over two views; it isn't needed to start. An object may still *seem* to carry over a hard cut, when both scripts place it by the same shared value.

**4. What shots share.** A Python module beside them (`style.py`, a character's builder, a camera's hand-over pose), imported by each. A palette, a font and an asset are values and files, and the daemon already keeps glyphs, fonts and blobs once, by content. An edit to a shared module changes every shot that uses it, and the film's build makes them all at once. A shot can't read what another shot's build found, such as where an object ended: its build would then depend on another, and they could no longer be built side by side.

**5. Time.** Each shot's clock starts at 0, so moving a shot changes none of its frames. In one scene, C11's `physics` drew 1,110 other frames after a move, because its clock rounded differently. To keep it so, nothing in a frame's key may carry the film's time. It doesn't today; a test holds it: one shot at two places in a film has the same keys and the same bytes.

**6. Review.** The contact sheet, the storyboard and lint run a shot at a time and are shown film-wide, a finding naming its shot. The film's own checks are few: rates, overlapping lines, and a cut point past a shot's end.

## What it doesn't replace

One long scene must stay fast too: a continuous 3D take, or a lesson whose objects live through many beats, can't be cut into packages. The work on presence (C12's `N1`), on the compile and on chunks goes on.

## The work, in order

1. `P.Film`, the film file, and a runner that builds the shots at once. The film's contact sheet comes first, since it needs nothing of the loop. (edit-preview, with C3 for the names)
2. The source over several packages, and the master through it. (C12's loop, with C7 for the sound and the parts)
3. `perf/c11/film.py` written both ways: every frame of the list has the shot's own key, and the table above is taken again on a quiet machine, with the encode.
4. The authoring guide: one scene for one idea, a film for a sequence of them.

**What would show the idea wrong:** the three `A1` videos turning out to need pictures that run over most of their cuts. The lessons above don't: they have only plain cuts.
