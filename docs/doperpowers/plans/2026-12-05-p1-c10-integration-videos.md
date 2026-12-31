# C10: Integration and the real videos

> **Parent:** `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, child `C10`, `parent-pin: f0064152461a6c5e686f4fe95104d2d01ba62d0b (sha256:5a6299e57c68e5a5808fe6df87524d98f90bbb25711f5de528536180a12d664d)`. Dispatched 2026-12-23. Owner of this plan: session C10-integration-videos.

> **Closed on 2026-12-31,** with Phase 1 as it stood (the last row of the Phase 1 spec's Decision Record): whole films and trials by new authors are no longer asked for, and no verdict on a film is waited for. All four films are finished, "The Kitchen Goes Left" in two versions; three are on `main` in `films/`, the fourth lies on the owner's MacBook (`~/.local/share/palladion-c10/`: `finished/`, and its scripts in `the_kitchen_goes_left/`). What they taught is in [the ledger](../ledgers/2026-12-23-p1-c10-findings.md).
>
> **What is left, for the choice of work after the pause:**
> - The builder reads a picture file again for every `ImagePaint` of it and makes its roughness map again for every surface: 26.2 GB for a scene that needs 1.6. The largest of the open faults.
> - Speech: stage directions in brackets go into the captions and shift the times of the words after them; two lines spoken at once wrote a caption that ends before it begins; a bed of sound can't be laid under several scenes.
> - The clay in `films/disc_method` turned violet at the edges of its shaded inner wall between the 54th and the 55th (with 3D light, unexplained).
> - `films/SUPPORTED`: `disc_method` is left out on a Mac until a Mac draws shaders on 3D surfaces; its comment still names torn clips, which are mended.
> - `films/tools/sync.py` takes no dissolves off, so it places events after one too late.

## Purpose

Phase 1 says that agents author and revise narrated videos mixing mathematics, 2D illustration, 3D and generated cuts, fast and at high visual quality. This child finds out whether the finished parts add up to that: whole videos are made by agents who know only what is public, and what they expose is fixed on `main`.

Four videos. Three are remakes of chapters whose parts have been development scenes since C3's first translations. **They find faults and prove nothing.** The fourth, on a topic nobody has worked on, decides.

## What is true today (2026-12-23, on the forty-seventh landing's tree, d69579b24)

| Needed for a first video | State |
|---|---|
| Film as a list of scenes, joined, with one loudness and one caption file | built (`P.Film`), and in the guide |
| Real speech through the materializer, one lock directory a scene | built; the guide names no command that buys it (C3 adds it in the 48th) |
| Lint, `--strict`, storyboard | built; checks frozen since d4e7dee67 |
| 10-bit masters (`master-1080p`, `master-4k`) | built |
| A video of 8 minutes or more whose words are about its pictures | **none** |
| A gate job that builds a whole film | none |

**C11's eleven-minute film does not meet `M1`.** It joins eleven unrelated shots with no thread between them, and speaks the repository's two locked takes over and over, "unrelated to the pictures" by its own account. It is a timing workload and stays one. So `M1` is made new, on the topic `A1` (a) names, and serves `A1` (a) as well: one film, not two.

## How a film is made

1. **The brief** states the question, the viewer, the length, and what must not be claimed wrongly. For a remake it is the brief the owner's own version was made from, changed only where that names Manim's tools.
2. **The author** is a fresh agent with the public guide, the docstrings, the brief and a command that runs a script on a GPU host. No engine source, no spec, no earlier film, and for a remake not the owner's version either. The author keeps a log of every point where it was stuck or surprised, as it happens.
3. **The first complete draft is kept** with the commit of the tree it was built on, before the author runs `--lint`, `--strict` or `--storyboard` for the first time. It is written on rehearsed speech.
4. The author finishes the film on rehearsed speech, and it passes `--strict`. **Speech is bought once**, for the finished words, and again only for lines that change.
5. A session that did not make the film watches it against the brief, with the sound's words and the picture together. What it finds goes to the author (content) or to the code's owner (engine).
6. The owner is shown the finished file with one sentence on what to look at. For a remake their own version is offered beside it.

**Where a finding goes.** An engine or SDK fault: to the session that holds the code, with the smallest script that shows it, followed until the fix is on `main`. A stumble over the guide, a name or an error text: to C3-Manim-Advisor. Taste and content: into the brief. Findings are kept in the ledger, `docs/doperpowers/ledgers/2026-12-23-p1-c10-findings.md`, one line each with its state.

**Where a film lives.** `films/<name>/`: script, `palladion.json`, lock directories, brief, and the first draft with its commit in `draft/`. Speech stays in the blob store; its hashes are in the locks and in `ci/blobs/c10.json`. Finished files are not committed. The reference set is never copied.

## Milestones

**M1: one narrated mathematics film, 8 minutes or more** (`precalc-unit-circle`, also `A1` (a)). Judged by:
- built from its script on a commit that is on `main`, with real speech and `--strict` clean, as a 4K60 master with captions;
- a gate job, `films`, that builds it, lints it with `--strict` and encodes it on the L4 and the mini, so that it keeps building. If its run is too long for every landing, it renders at the preview preset there;
- shown to the owner. A note on something the engine did wrong is fixed before `C10` closes; a note on taste goes to the briefs.

**M2: `A1`'s three videos.**

| Video | Topic | Waits for |
|---|---|---|
| (a) | `precalc-unit-circle` | nothing: it is `M1`'s |
| (b), illustrated, 3 minutes or more | `ap2-u15c01-blackbody-photoelectric`, in the look the owner chose (gradients, soft shadows, glows, grain) | C2's SDK entries on `main`: gradients, imported SVG art, groups and clips, shadows and glows; and the owner's word on its style, which the `cinematic-2d` study asks for (they raised the bar for 2D on 2026-12-23) |
| (c), mixed, 2 minutes or more | `calcab-u8c05-disc-method`, with a generated potter's-wheel shot | the 3D light design's entries; the draw of clips (C2's image node); the owner's go-ahead for the shot's final tier |

C7's sound effects, once on `main`, are used in (b). A brief is written when its film can start, not before, so that it asks for what exists.

**M2b: the video that decides.** After the three, with the engine and SDK frozen for it. Its topic is chosen then, to fill the most empty cells of the parent's table: a narrated drawn film in a style other than `raindrop`'s, with a generated cut, 3D, music and effects, outside the owner's lessons, 8 minutes or more, then revised once in earnest. A session that built none of the parts writes the brief and the revision, and seals the revision by its hash before the author starts. If it forces a change of the engine or the SDK, it becomes a regression film and another topic follows.

**M3: records,** taken from each film as it is made:
- *Scheduling:* every visual event within a frame of its cue in the lock. Computed for all events, from the package.
- *Speech sync:* 20 words a film, chosen by a seed before the master is heard, their onsets marked in the decoded master by a session that does not see the cue times. At least 90% of the events within 100 ms, none beyond 200.
- *Cost, not gated:* wall-clock time, build attempts, provider cost for a finished minute, with takes that were thrown away counted.

## What proves what

| Film | Evidence for |
|---|---|
| (a), (b), (c) | nothing in the parent's table; they are regression films once made |
| (b)'s first draft and finished film | C8's lint and storyboard, by C8's plan |
| `M2b` | the empty cells it fills, named when its topic is chosen |

## Records

| Film | Length | Events within a frame of their word | Words within 100 ms, by ear and eye | Runs | Speech |
|---|---|---|---|---|---|
| (a) unit circle | 9:58 | 193 of 193 | 20 of 20, the farthest 83 ms | about 60 | 3,477 credits, 349 a finished minute |
| (b) Light Comes in Lumps | 7:10 | 105 of 105 | 20 of 20, the farthest 80 ms | not counted | 2,113 credits, 297 a finished minute |
| (c) What a Curve Can Hold | 8:02 | 139 of 139 | 20 of 20, the farthest 72 ms | not counted | about 2,800 credits, 350 a finished minute |
| `M2b` The Kitchen Goes Left, first film | 11:18 | no events hang on words; people talk | lips: 20 of 20 openings, the farthest 91 ms; captions: 20 of 20, the farthest 40 ms | not counted | 1,650 credits, 146 a finished minute |

The 20 words were drawn by seed 20261224 and marked on waveforms and spectrograms by an agent who had only coarse caption times. 11 marks are of high confidence, 8 of medium, 1 of low. Script: `films/tools/sync.py`.

(b), (c) and `M2b` were marked blind in the same way (seed 20261230, 2026-12-30), by a model on waveforms and spectrograms of the finished films. Of the first 20 lines of `M2b` with a mouth in view, 16 have an opening to time. In 4 the mouth is held: shut through "I had hold of the tap" and "Evidently" in wide pictures, open before "May we go on?", and a closed face under the last words. The draw went on to 20 openings. `sync.py` adds the shots of a film without taking off its dissolves, so it places events after one too late (0.8 s in (c)); (c)'s figure is corrected for that by hand, the script is to be mended after the pause.

## Decisions

| Date | Decision | Why |
|---|---|---|
| 2026-12-23 | `M1` and `A1` (a) are one film | The same topic, the same bar; a second mathematics film would find little that the first does not |
| 2026-12-28 | `M2b` is "The Kitchen Goes Left", not "Strike the Sea" (an opera house of painted flats and fire) nor "Thursday" (a pigeon that walks home) | The owner's choice, on C10's recommendation. A layered paper theatre under a moving lamp is a sample in `C12`'s drawings in the light, and a small theatre is in `C11`'s set, so the opera would have been the least new subject. Drawn people in a solid 3D house that is cut open has been nobody's test |
| 2026-12-23 | Remakes use the owner's own briefs and hide the owner's version from the author | `A1` asks for a side-by-side comparison of two films from one brief; a translation of the owner's script would compare renderers only |
| 2026-12-23 | One author writes a whole film | What is on trial is whether one agent can carry a film with the guide; splitting it would put the seams in my hands |

## Progress

- [x] (2026-12-23) C11's film read against `M1`: it does not meet it.
- [x] (2026-12-23) The unit-circle film is finished on rehearsed speech: 10 min 19 s, 11 scenes, by one author with the public guide only. Its first complete draft was kept before any review tool ran (10 min 10 s). An editor who saw neither script nor notes watched that version: nine faults that had to change (a false sentence, a wrong equation, an arc whose meaning changed), all fixed. Branch `c10/unit-circle`.
- [x] (2026-12-24) Its speech: 42 takes, 3,477 ElevenLabs credits, each bought once. The owner approved up to 12,000 credits for (a), (b) and (c). A speech recogniser heard every number and letter as written.
- [x] (2026-12-24) The film on the real voice: 9 min 58 s, 4K at 60 pictures a second with captions, encoded in 32 s on an L4. It built at the first try on the bought voice, with two moves late by 0.03 and 0.1 s. Its author was told 30 pictures a second by my mistake; one number made it 60.
- [x] Shown to the owner on 2026-12-24; no verdict, and none is waited for since 2026-12-31.
- [x] Its landing with the gate job `films` (#917), in the 52nd. With the 51st's engine (a294acd576) the job passes on an L4 in 33 s, every compared picture as stored. On the mini the whole job last ran with the 49th's (105 s).
- [x] (2026-12-27) (b), `Light comes in lumps`: 7 min 7 s, 1080p, by one author who had the public guide, in the style the owner chose, scenes in painterly light and explanations in refined motion design. The first complete draft (6 min 12 s) was kept on 2026-12-26 before any review tool ran. Three strangers watched it in turn (78, 84 and 28 faults); `C8` has the draft and the finished cut with their lists. The owner: "frame rate I guess is structural, film overall looks good."
- [x] (2026-12-28) Its last cut: 7 min 10 s, new sounds, 4K and 1080p, on the 52nd's engine.
- [x] (2026-12-28) (c), `What a Curve Can Hold`: 8 min 2 s, 1080p. Its draft was kept on 2026-12-26 before lint and `--strict` ran; two strangers' lists and three rounds of listening are answered. Shown to the owner on 2026-12-28; the verdict is open.
- [x] (2026-12-29) Both films are on `main` with the 55th (#1210), built by the gate's `films` job: `--strict` and the sheets of all three films. The disc film's sheet was drawn anew there for calmer colours (#1234), looked at and accepted. The painted film is made on a Mac too; the disc film stays on Linux until a Mac draws shaders on 3D surfaces.
- [x] (2026-12-30) The films' rows in the table above.
- [x] `M2b`, "The Kitchen Goes Left" (chosen by the owner on 2026-12-28 from three stories by a writer who had built none of the parts): a city cuts an apartment block in two and rolls the halves apart with the tenants inside, through the home of a couple who haven't spoken for three years. A comedy of 8 minutes or more, no lesson: ink-drawn people in a solid 3D house, a building that breaks, one generated television report, several voices, music that comes from the picture. The engine and SDK are frozen for it at the 54th landing's 7cfcc1bb77. It was 44acbdc094 until 2026-12-28; it moved once, before the first draft, because a cloud or body of air with an open shutter could hang the card there. The difference holds that mend, tests and small mends, and no name an author writes. Its brief and its one large revision were written before any author started; the revision's text is sealed until the finished film has been seen, SHA-256 `55051d84e36039280c6d6ba7343be36bbb62d77d8145d3bfea0ba6ebae40cbfa`. The owner allows 25 dollars for pictures and generated shots and 5,000 credits of speech, the revision included. Painted figures are held drawings (the owner, 2026-12-28); sounds are real ones, heard by a listening model from the first draft on.
- [x] (2026-12-28) `M2b`'s look: 45 s of its talk scene with bought voices, and a night and a winter still. Drawn people stand in lit solid rooms; a viewer who knew nothing told the story right. Shown to the owner. 1.48 dollars and about 1,065 credits so far. The author opened no review tool's output; two early `--storyboard` runs were deleted unseen.
- [x] (2026-12-30) `M2b`'s film is finished and before the owner: 11 min 18 s, 1080p, 17 scenes, 128 captions, by one author who had the public guide only, on the frozen engine, which needed no change. Its draft was kept after the first complete rendering and one round of changes to the scripts, before any review tool ran. A stranger's 91 faults on the first cut (4 that spoil a moment) and ten more on the second are answered. 7.62 dollars and 1,650 credits (`eleven_v3` costs 0.4 a character): 0.67 dollars and 146 credits a finished minute.
- [x] (2026-12-30) Its large revision, opened after the first film was finished, hash as sealed: no accident in the middle, a house that rolls on all day without a stop, the whole conversation spoken over a gap that grows from 3 to 28 metres. A second film of 13 min 23 s, 1080p, 21 scenes, 155 captions, by the same author on the same frozen engine, in about 12 hours of the clock from the first new word to the finished video. Of its 107 spoken lines 24 are the first film's; 194 drawings are new; the house, the rooms and nine scenes stayed almost as they were ("the house needed nothing new: two halves and a gap that is a value"). About 3.06 dollars and 2,823 credits. The first film still builds beside it, all 16 scenes. Both are before the owner (t206); in all 10.68 of 25 dollars and 4,473 of 5,000 credits.
- Not done, and no longer asked for (2026-12-31): the owner's verdict on `M2b`, and its 4K.
- [x] (2026-12-24) `palladion-materializer run film.py` buys a whole film's speech (#878, on `main` with the 49th).
- Findings so far, and where each stands: [the ledger](../ledgers/2026-12-23-p1-c10-findings.md).
