# C7 — Media and Assembly: from rendered frames to a finished video

> **Parent:** `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, child `C7`, `parent-pin: 452bdb181dc4a1097701eb1ed17e6329a34aaefe (sha256:e4f1f4bc117b4e78318ea50348c581fc66b40492594ddc2a2e5b8ef9a08b11ee)`. Root: `docs/doperpowers/specs/2026-12-05-palladion-design.md` (`I3`, `I5`). Contracts read: `C1`'s `Y8`, `Y11`; `C12`'s `NX2`, `NX5`, `NX7`; `C6`'s lockfile and blob store rows of the interface ledger. The child's section in the parent is the design; this document settles what it leaves open for the half that does not wait for `C12`.

## Purpose

An author runs one command and gets a video they can publish: picture, narration at an even loudness, and a caption file. After an edit, the same command re-encodes only the stretch that changed, and a render that was killed goes on from what it had finished. None of this needs Python once the package is built, so a rented machine can do it.

The first consumer is `C10`'s first video: at least 8 minutes, narrated, finished and captioned. `M1` below is what it needs and nothing more.

## What is on main, and what is missing

| Acceptance item | On main at the parent pin | Missing |
|---|---|---|
| Encode | hardware sinks (VideoToolbox, NVENC) with no CPU copy, 8-bit HEVC, no reordering; lossless FFV1 through readback; the `encode-check` gate | everything beyond one file per job |
| Assembly | nothing: `--encode` writes a silent file | the mix, the captions, the join |
| Captions | the words are in the lockfile only; a package holds a narration's audio, place and length | the words in the package |
| Chunks (`A2`, `A4`) | frame keys and render keys per frame (`palladion keys`), solved beats in the package | the chunk plan, keys, store and reuse |
| Resume | an encode is all or nothing | chunks that outlive the daemon |
| Shard parity (`A4`) | `palladion render --frames` draws any range from a cold start | the standing test, and workers that encode |
| Second machine (`A4`) | the package is closed; the blob closure exports (`C6`) | the assembly half: a master and captions with no Python, network or checkout |
| Media in | the clip's slot (`GeneratedClip`), locked blobs with what the file does not say (`media`) | cadence, colour, decode, clip audio, the draw |
| Frame cache bound (`I3`) | entries by render key, never evicted | a size bound and eviction |

## Decisions

- **D1 — The client assembles; the daemon only makes chunks.** Joining, mixing and captions need no device, so they run in the native `palladion` binary (`cpp/media`'s assembly library, which links no GPU code). The daemon's queue is held only for GPU work, a crash in a decoder or a muxer ends one client, and the same code serves a machine without Python. The Python runner starts that binary, so the sequence exists once. The runner hands over the hash of the package it built, the command reads the package once, and every request carries that hash, so a package replaced meanwhile is refused and never mixed in.
- **D2 — ffmpeg does the codecs and Matroska, as a child process** (`FD12`'s boundary, the pinned binary); the finished `.mp4` is `D16`'s, and its sound `D19`'s. Measured on 2026-12-22 with the pinned 9.1: joining closed-GOP HEVC files by its concat reader with timestamps rewritten from the packet index gives packet `n` at exactly `n / rate`, and the joined file decodes to the chunks' own frames. In Matroska the clock is 1 ms, so a timestamp there is `n / rate` rounded to 1 ms, never accumulated. The rewrite holds only while nothing is reordered; B-frames would carry each packet's own offset.
- **D3 — The words travel in the package.** `NarrationClip` gains the spoken `text`, its `words` (code-point range and Flicks from the first sample, the lockfile's `speech.words`) and whether the timestamps are cue-grade. They are inside the package hash, because the caption file is an output that depends on them; no frame key moves. `C8`'s timeline table reads the same record. Refused at build: a range outside the text, words out of order, a time outside the audio.
- **D4 — One loudness pass, linear.** Every stem is placed at its solved start to the sample (48 kHz: 14,700 Flicks a sample, exact) and summed; the sum is measured (EBU R128) and takes one gain to the target, with a true-peak limiter behind it. No dynamic normalisation: it would change the balance inside a sentence. Defaults -14 LUFS and -1 dBTP, both settable. A silent sum takes no gain. Every start, and the track's length, is rounded to a sample by itself from its solved Flicks, so nothing accumulates at rates whose frames are not whole samples (29.97).
  - Measured on the locked `circle_area` narration: -22.4 LUFS in, -14.5 out at a peak of -1.0 dB, with no shift through the limiter or through AAC (the muxer's edit list removes the 1,024 priming samples).
- **D5 — Captions are made at assembly from the words**, as WebVTT: at most two lines of 42 columns (a wide character counts two), broken at a sentence end first, then at a clause, then at the width. A caption starts with its first word and never overlaps the next. The text is what is spoken.
- **D6 — Nothing half-made is ever published.** A file is written beside its target and renamed once its frames and its sound are as many as was asked (an `.mkv`, which ffmpeg writes, is read back for it). The old captions go first (`scene.vtt` is `scene.mp4`'s, `scene.mkv.vtt` the lossless `scene.mkv`'s), the video takes its name, the new captions follow, as the encode job orders its own two files: a kill between them leaves a video without captions and never one beside another's. A mix that fails publishes nothing: the picture alone is a hidden temporary, and the previous video stays. A rehearsal's video, whose narration is silence, is named `<stem>.rehearsal.mp4` wherever it is written.
- **D7 — A chunk is a run of frames cut where a beat starts or ends**, by a rule that depends on what the frames are and not on where they stand (`cpp/media/include/palladion/media/chunks.h`): among the solved leaf boundaries, one is a cut when no other within two seconds wins over it, by the smaller frame key, and a stretch without a cut longer than twelve seconds is divided every eight. A minimum distance counted from the previous beat, or a maximum counted through beats too dense to cut at, would move every later cut when one early beat grows; this rule finds the same cuts again within a window or two of an edit.
  - Boundaries a frame or two apart count as the first of them. The SDK's timelines hold one-frame steps around a beat's start, and with the choice left to the key an edited beat could move the cut into it by a frame and change the chunk before it.
  - Where beats are further apart than two seconds, a chunk is encoded again only when it has a frame whose render key is new. Among denser beats a cut near the edit can move, and then a chunk or two beside it are encoded again with frames that are all old (`A2`'s wording taken strictly forbids this; no rule that finds its cuts from content avoids it).
  - *Measured (L4, 2026-12-22):* opening and closing an NVENC session takes 0.31 s, as long as about 190 light 1080p frames. So one session writes a whole request's chunks, with a key frame forced and the parameter sets repeated at each cut (`HardwareSinkOptions::parts`), and a chunk costs one key frame, which the two-second key frame interval has nearly everywhere already.
- **D8 — A chunk's key is `H(encode settings, preset key, the digests of its frames' descriptions in order)`, stored under the render epoch's directory** in the cache root, as the frame cache is. Within one epoch this is the address by render keys that `I3` asks for. The digest (`cpp/scene`, the root spec's frame key as `C12` builds it) splits frames as today's frame key does, but for the last place of a product under a moving view, and costs a third of it or less, which decides how long an edit of a long video takes; the daemon remembers those of the last eight packages. `render_key` in the video's list is made from the digest, so it is not the name `palladion keys` and the frame cache give that frame until they move to it too. Leaving the epoch out of the hash lets assembly accept a chunk another machine made for the same frames, when it is handed that machine's directory explicitly. Never looked up across epochs by itself: the epoch is what tells a changed shader, colour transform or engine from the same one. A chunk therefore records its backend, engine build, shader pack and colour configuration, and a foreign one is taken only when all but the build are this engine's and its build is this one or one the caller names. The shaders are compiled into the engine today and only the build id tells two sets apart, so the shader pack recorded is the same for every build: naming a build says its shaders are these.
- **D9 — One chunk is the unit that is started, finished, refused and asked for again.** A request lists every chunk that is missing. The daemon returns after the chunk it is on when an edit-loop job waits, or when another master does and it has worked for at least 1.5 s, so that two masters do not spend their time opening encoders; the client asks for the rest, and gets its turn once the edit is over (`Turns`, `job_queue.h`). A chunk is published when its sink delivered exactly the planned number of frames, reported no failure, and the backend counted no error; it stays good if a later one fails. Its record holds the digest of its bytes, checked when it is taken for a join: a damaged packet passes a stream copy and every timestamp check. On `C12`'s loop each chunk is an engine job, as many open as there are encoder sessions, and only the hand-over of frames is ported (agreed with palladion-e4, 2026-12-22).
- **D11 — An assembly owns the chunks it will join.** Each is hard-linked into a working directory of the run's own as it is found or made, so neither eviction nor another run's replacement can take it before the join. The run holds a lock on that directory; one whose owner was killed is removed by the next run.
- **D12 — The store is bounded and shared.** `<cache root>/chunks` holds the chunks by epoch and the finished sound tracks, 8 GB at most (`PALLADION_CHUNK_STORE_GB`), the least recently used going first at the end of each run. An entry is a directory that appears by one rename: the file, and a record with its digest and its makers' identity.
- **D13 — Every `--encode` goes through chunks**, narrated or not, so an edit to a silent scene is as cheap. `palladion encode` and the daemon's `encode` job stay as they were, for the comparisons that read one file from one session.
- **D14 — A long sound is encoded in pieces of five seconds, or longer ones once there would be more than 32, side by side**, and joined packet by packet. The pieces share one grid of 1,024 samples and overlap, and the join is a packet where both encodes chose the same transform windows, so the overlapped halves that meet cancel as they do inside one encode. Two neighbours that never agree are encoded again as one piece. A cut that would fall in silence is where the next sound begins, since what the encoder does in silence depends on what came before it. The pieces follow from the sound alone: a machine's threads change no byte.
- **D15 — A film's shots are planned one after another, encoded in one job, and mixed and joined as one video.** (`palladion.film/2`; the design is `2026-12-22-film-of-shots-design.md`.) A single package goes the same way, as one shot.
  - *Every shot starts a chunk*, however short it is: a cut needs a new picture anyway, no chunk then spans two packages, and a shot that moves is encoded nowhere again. The plan of a shot that is cut is that of the frames it shows (`chunk_plan`'s `first` and `end`).
  - *A passage between two shots is a part of its own*, planned and encoded as a shot is: its two shots' plans leave its frames out, and their sound, captions and overlap check don't. It is one worker's whole, the one that has its first frame. Only the frame loop makes it, so a shot beside it that the loop refuses refuses the film, before anything is encoded where the plan says so.
  - *Sound is placed by each shot's clock*, which starts `first` frames before its cut. Speech and its captions are whole; a generated clip sounds only while its picture shows. Speech outside the film, and two shots' lines over each other, are refused by name. One loudness measure covers the film, its music included.
  - *A shot that the frame loop refuses goes to the present renderer alone.* The two renderers' streams open with the same parameter sets (measured at 320x180, 720p, 1080p and 4K), so they join. The video's list has each shot's renderer.
  - *One `chunk_encode` job makes the chunks of all shots that the frame loop draws*, so neither the GPU nor the encoder stops at a cut. The loop sees one stream; its source (`cpp/render/source`, `film.h`) knows whose each position is, opens a package at most four shots ahead and lets it go behind, so a film's memory doesn't grow with its shots. The kernels of every shot's formulas are made before the first frame. What the plans found is remembered in the daemon, and a package is opened again only to draw it. The present renderer takes one package a job.
  - *Measured* on a shared L4 (2026-12-23, `--no-cache`, medians of 3 at 1080p and of 2 at 4K): eleven of the library's shots, 20,271 frames, take 13.1 s in one job, 15.2 with a job for each shot, and 16.2 as one long scene; at 4K 22.7, 25.5 and 29.2 s.
- **D16 — The engine writes the finished `.mp4` itself** (`cpp/media/src/mp4.cpp`). ffmpeg's join copied the file twice, to put the index in front, and then had to be read back by ffprobe. Every picture's size and time is known before the first byte is written, so the index goes first and the chunks' bytes are copied once, from several threads. ffmpeg still describes the first picture (the `hvc1` entry with the parameter sets and the colour tags), so what a player is told is what it was told before. A test compares each packet and each stream field with ffmpeg's own join of the same chunks.
- **D17 — A take is decoded once, and checked then.** The decoded sound is kept in the store under the take's digest, so an edit that moves lines or changes one decodes only what is new. The mix is summed, measured and limited in stretches side by side. The limiter gives gains and touches no sample until its gain is settled, so the loudness is measured once, and again only where peaks were taken; true peaks are worked out only where a sample is loud enough for one to matter. No encoded piece of sound is kept from one version of a film to the next: the gain follows the whole film's loudness, and a line moved by a frame lies elsewhere in the 1,024-sample grid.
- **D18 — A scene's sound effects** (the owner, 2026-12-23; `scene.add_sound`, schema 44's `SoundClip`). A sound names an interval of the timeline, one of its edges and an exact offset (its event), and how long before or after that the file begins; it is no part of the solve, so it moves with an edit and adds no frame. In a film it goes with the picture of its event: heard over the shot before when it begins ahead of it, over the next when it rings on, and not at all when its event is cut away. The mix's one gain is worked out from everything but the effects, so the speech is as loud with them as without; effects alone take no gain. Lowering music under speech is Phase 2's.
- **D19 — AAC is encoded in the process, by FAAC 3.1.1** (`cpp/media/src/aac.cpp`; LGPL-2.1, no dependencies, built from its locked source by `deps.d/c7.lock`), at up to 256 kbit/s. It takes the least time of the encoders tried and is no worse to the ear than the one it replaces. A minute of narration, music and effects, one thread of an L4 host (2026-12-23), reading the file included for the first two; noise against the masking threshold in half-Bark bands, averaged, and the share of bands where it is over the threshold:

  | Encoder | time | noise | over |
  |---|---:|---:|---:|
  | FFmpeg's, its quickest search, 192 kbit/s (before) | 0.93 s | -18.2 dB | 0.12% |
  | FAAC, 192 kbit/s | 0.16 s | -19.8 dB | 0.00% |
  | FAAC, 256 kbit/s (now) | 0.16 s | -24.4 dB | 0.00% |
  | fdk-aac 2.0.3, 192 kbit/s, with and without its afterburner | 0.83, 0.36 s | -20.3, -18.3 dB | 0.01, 0.03% |

  The order is the same for speech, electronic and orchestral music, and effects alone, but for one: on the orchestra FAAC at 192 has 1 dB more noise than FFmpeg's, and 4 dB less at 256. Apple's encoder is as good and takes three times FAAC's time on a Mac. Sweeps, clicks, noise, square waves, silence and samples over full scale come back as they should, the same from FFmpeg's decoder and Apple's. That measure is ours. Two public ones agree (peaqb-fast's PEAQ, where 0 is no audible difference and -1 one that does not annoy; visqol-python's audio score, 4.73 at most), what `D19` replaces first, FAAC at 256 kbit/s second:

  | Passage | PEAQ | ViSQOL |
  |---|---:|---:|
  | narration | 0.04, 0.13 | 4.73, 4.73 |
  | narration over music | -0.06, 0.12 | 4.72, 4.73 |
  | orchestra | -0.17, 0.08 | 4.70, 4.72 |
  | electronic music, hi-hats | -0.31, -0.24 | 4.71, 4.72 |
  | applause | -0.07, 0.17 | 4.71, 4.72 |
  | breaking glass | 0.07, -0.07 | 4.73, 4.73 |
  | clicks over silence | 0.11, 0.12 | 4.73, 4.73 |
  | synthetic cymbals | -0.35, -0.05 | 3.86, 4.37 |

  Hi-hats, glass and cymbals are with the 21 kHz band it has now, the others with 20. With 22 kHz the cymbals fall to -2.1 by PEAQ. Nobody has listened to a comparison.
- **D20 — Footage: a picture that changes with time** (`docs/doperpowers/specs/2026-12-25-footage.md`; schema 61's `Footage`, `ImagePaint.footage`, a shader's texture by its node). A frame of a video is one more picture named by a hash, so every place that draws a still picture draws it, in 2D, on surfaces and in shaders.
  - *The name is worked out before anything is decoded* (`cpp/ir/footage.h`): the clip's (file, colour, chroma filter, what the match is fitted to) with the frame's number laid over its first eight bytes, so whoever decodes reads the number back and no table of names is kept. Evaluation makes the name from `SampleTime` as the shutter opens, and every step of the frame shows that one.
  - *A generated clip that states no `SampleTime` keeps its slot's clock* (`D10`'s cadence), which moves only while the slot lasts: the rest of the film is still known to stand still.
  - *The bytes are made in the renderer's loaders* (`ir::ResourceFn`'s `PictureSource`, `cpp/media/footage.h`): decoded by ffmpeg, converted on the processor, then the same copies as a still picture's. One decoder reads a stretch of a clip for all threads and keeps the last frames; up to four stretches of a clip are read side by side. Converting on the GPU from the decoder's planes would spare the upload and the copies' making; it waits for a film that shows this is what it waits for.
- **D21 — An author's own file is read as it is, and its sound follows what is seen.** No second file is made of a phone's: the reader takes each frame's own time from the file's index, turns the picture by quarters, and brings HLG and PQ to the standard range by one curve on the brightest of the three colours (paper at 203 cd/m2, BT.2390's shoulder to 1,000). Which second is shown when is an expression of the scene's time that the SDK writes once every clip and presence is known, so a speed that changes is summed there and no frame reads the one before. The sound is `SoundClip`s `with_picture`: one for each stretch at the file's own speed, each with the video's opacity over time as its levels. It counts for the mix's loudness, as a generated clip's does, and a film's cut and passages treat both alike.
- **D10 — Clips are not drawn on the present renderer.** `C2` adds the image draw as a node on `C12`'s graph. What survives is built here: which source frame an output frame shows, the decode by blob and frame index into the clip's own planes with their tags beside them, the reference colour conversion the GPU pass is tested against, and the clip's audio. A decoded frame's identity is the blob, the source frame and the conversion's settings, never a hash of its pixels.
  - Agreed with palladion-e4 (2026-12-22), who has the graph: the draw gets the decoder's planes, NV12 or P010, and does the upload, the conversion and any reduced levels; it is on the Screen only in Phase 1. Several readers may have one clip open, each with a decoder of its own, in order from one task; what is read is the caller's to hold, and can go straight into the caller's memory. The chroma filter is bilinear and named in the identity.
  - The package says what a clip's file is (schema 38, `ClipFile`), the lock's record being the only place where an untagged file is given a meaning. A file with uneven frames, a rotation, pixels that are not square or HDR colour is refused where the video is bound (`CLIP_NOT_READABLE`), and by the reader again.
  - The colour match is one affine map for a whole clip, fitted on the ends that were conditioned and held close to the identity. Its identity is that of the pictures it is fitted to, so nothing is decoded to name a frame.
  - *Measured (S4's Wan 3.0 clips, both ends of six):* read as BT.601 they are 0.2 to 5.8 dB nearer to the frames they were given than as BT.709, as `S4` found; read with chroma at the centre of its four pixels, nearer again at all twelve ends, by 0.04 to 1.2 dB, so that is what an untagged file now means. The match gains 1.9 to 2.7 dB on the illustrated clips' first frames and next to nothing on the mathematics. Reading in order gives 913 to 3,968 frames a second (1080p to 480p) on palladion-cpu.
  - A clip's own sound is mixed from its slot's start and ends with its picture. No interpolated file is made yet: RIFE waits for the draw, when a clip can be seen.

## Milestones

**M1 — One finished, captioned file.** What `C10`'s first video waits for.

1. *The assembly library* (`cpp/media/`, target `pld_media_assembly`): stems and mix (`D4`), captions (`D5`), join and mux (`D2`, `D6`).
2. *The words in the package* (`D3`; schema number from palladion-architecture-design).
3. *The commands:* `palladion master <package>` with no Python, and `scene.py --encode`, which gives the finished file. A scene without narration gets a file with no audio track and no captions. The daemon's `encode` job and `palladion encode` stay as they are: `C12` compares against them.

   Holds when: `examples/circle_area` gives a playable narrated file and captions on the Mac and the L4; a synthetic package of at least 8 minutes at 60 fps, its narration made of locked takes, gives one file whose frame count, length and audio length are exact, whose narration sits within one sample of its solved start in the decoded audio at the first and the last clip, and whose captions name every word once, in order; an interrupted run leaves the previous video whole or a complete new one; a caption-only edit replaces the captions; a 29.97 fps scene passes the same checks.

**M2 — Chunks, reuse and resume.** `D7`, `D8`, `D9`; `palladion master` goes through them.

   The sound is encoded beside the picture and kept by what it is made of, so that an edit which moves no narration joins in the time of a copy: at `M1` encoding nine minutes of AAC is most of the join.

   Standing gate: `chunk-check` (premerge), on real scenes.

   Holds when: `A4`'s chunk bullet passes for HEVC and, bit for bit against raw frames, for FFV1; `A2`'s two incremental fixtures pass, judged by which chunks are the same ones and which frames were drawn, with a beat that grows and one that shrinks among beats too dense to cut at every one; a master whose daemon is killed partway is finished by its client, encoding only what was missing; a sheet asked for during a master waits for at most one chunk job. The store is bounded, and two masters at once under a bound smaller than either still finish.

**M3 — Workers and the second machine.** `palladion chunks <package> --frame-range A:B` encodes the chunks that start in the range, so ranges cut anywhere cover each chunk once; `palladion master --chunks DIR` takes what workers made.

   Holds when: `A4`'s shard-parity bullet and the assembly half of its second-machine bullet pass; chunks from the mini and from the MacBook join, and a join of chunks with different parameter sets either decodes to exactly the separately decoded frames or is refused by name; a chunk of another shader pack or colour configuration is refused.

**M4 — Media in, up to the draw** (`D10`).
   - Cadence: 30 into 60 shows each source frame twice; other rates take the nearest in time, ties to the earlier; a clip pinned at both ends whose slot is not its own length is retimed whole, never trimmed.
   - The package and its blobs alone decide how a clip conforms: what the file does not say about itself (its tags, alpha 254 as opaque), whether its ends are pinned, and an interpolated blob where there is one all travel in the record.
   - Stills, the colour match at a conditioned cut and the transition policy are values computed here; seeing them in a frame is checked with `C2`'s draw, and `C7` does not close before that.
   - The decoded frame's interface is agreed with `C2` before it is fixed.
   - Learned interpolation (RIFE) is a per-clip option made ahead of the render as a new blob. It brings a dependency, so it is the last step here.

   Holds when: on the locked clips already in the store, each output frame's source index is right at both ends and in between, decoded colour matches `S4`'s supplied frames as `S4` measured it, and a clip's audio starts on its slot.

**M5 — The frame cache's bound** (`I3`): 10 GB at most (`PALLADION_FRAME_CACHE_GB`), the frames served longest ago going first, kept while a job runs by a thread of the daemon's; a reader needs no lock, an entry that is gone is a miss; and the disk and memory peaks on the 8-minute video that `A2` asks to be recorded.

Encode and end-to-end throughput are recorded at each milestone. `C8` reads `M1.2`; `C10` starts at `M1`.

## Waiting for C12

Not built here until `N2` and `N4` are on main: encoder sessions and several at once; the hand-off; repeated still pictures (palladion-e4's decoder findings on `c7/repeat-decoders`); 10-bit and dithered output; B-frames and software archival encoders, whose sinks would be written twice; `A2`'s fixtures again on the new keys; `NA4`'s finished-file rows. 

`C4`'s player test fixes the colour tags; until then a master carries `C1`'s provisional ones (BT.709 with the sRGB transfer). What an upload does with that transfer is worth a look with `C10`'s first video.

## Verification

- Everything without a device runs as `ctest` on Linux and macOS: the mix against sums computed in the test, caption rules on Latin and CJK text, the join on FFV1 and on a small committed HEVC stream, refusals by name for a missing or altered blob.
- What needs an encoder is a gate job in `ci/jobs.d/c7.toml` on `mac` and `l4`. Linux builds go to palladion-cpu.
- Joins, sync, loudness and byte identity are properties, checked over inputs and against ffmpeg. How a finished film looks and sounds is judged, before this part is called done, on one new narrated film, made by a session other than this one and first played once C7 is frozen (owner's ruling, 2026-12-23: samples, not targets). `C10`'s added film (`M2b`) serves. It is listened to from start to end as well as measured, and what it must contain for this part is: at least three shots, with speech that runs over a cut; music under speech and alone, from more than one file; sound effects placed on events of the picture; a clip with its own sound; and one edit of a line's words after the first finished video, listened to again. `foundation_seams`, `circle_area` and `C11`'s eleven-shot film are regression tests.
- Each pull request gets one independent review at medium; this plan gets one before `M1.2` is offered.

## Progress

- [x] (2026-12-22) Grounded against main; `D9` and `D10` agreed with palladion-e4; `D3` agreed with `C8`.
- [x] (2026-12-22) Independent review of this plan: eight findings, all taken (`D1`, `D4`, `D6`–`D9`, `D11`, `M4`).
- [x] (2026-12-22) `M1` is on main (#658, in the 44th landing). `master-check` holds on the L4 and the mini.
- [x] (2026-12-22) `M2` is on main (#670, in the 44th; one review, seven findings, all taken). `chunk-check`, `master-check`, `encode-check` and `examples` hold on the L4 and the mini. Measured on the L4, the 8.91-minute narrated scene (32,078 frames, 640x360, 53 of its 67 chunks repeats of others):

  | | `M1` | `M2`, nothing kept | `M2`, run again |
  |---|---|---|---|
  | picture | 6.9 s | 2.4 s | 0.12 s |
  | join, with the sound's encode at `M1` | 11.5 s | 1.2 s | 1.3 s |
  | the whole command | 18.7 s | 22 s, 20.5 s of it mixing and encoding the sound | 1.7 s |

  A sheet asked for during a master took 1.5 s. A first run was as long as its sound, 7 s of mixing and 13 s of encoding on one thread each, until the next item.
- [x] (2026-12-22) `M3` and `M5`'s bound are on main (#679, in the 44th; one review, six findings, all taken), with the sound's work shared over threads (`D14`). `worker-check`, `chunk-check` and `master-check-long` hold on the L4 and the mini. The MacBook's and the mini's chunks of one scene (2026-12-23): the finished video's were refused at first, since an M1 Max's encoder states a decoder's buffer of 11 pictures and an M4's 5 and all else is equal. Joined since, by the largest: 2,655 frames of six chunks, each its own chunk's, and the same from Apple's decoder; the lossless ones too. That was the join alone, over the chunks' files; `palladion master` over both halves was not run again. The 8.91-minute scene from nothing takes 5.9 s in place of 22: 4.6 s of sound beside 2.0 s of picture, and 1.0 s of joining.
- [ ] (2026-12-22) `M4` is on main but for interpolation (#684, in the 44th; one review, five findings, all taken): the reader, cadence, colour, match and identity (`pld_media_clip`), schema 38 with the SDK's and the materializer's side of it, and clip sound in the mix. What `C2`'s draw needs is there; its acceptance in a frame waits for that draw.
- [x] (2026-12-22) On main (#735, in the 45th): the chunk plan of a long video of real shots (`C11`'s film: 20,271 frames, eleven shots) is remembered. On the L4, `palladion chunks` of its first chunk took 22.6 s on every run, nearly all of it frame keys. It now takes 7.2 s the first time after an edit and 2.1 s for a package the daemon has seen.
- [x] (2026-12-22) On main (#741, in the 45th): the mix's loudness and limiter over threads, and `palladion master` names a generated clip whose picture it leaves out.
- [x] (2026-12-23) On main (#761, in the 46th): shorter pieces of sound for a short track (`D14`). `master-check` holds on the L4 and the mini.
- [x] (2026-12-23) A film of shots (`D15`): #799, in the 47th; one review, three findings, all taken. `film-check`, `chunk-check`, `master-check` and `worker-check` hold on the L4; the mini's run is in its queue. On top of it are #800 (the SDK's `P.Film`, with music) and #808 (one job over all shots). With 10-bit videos (#798), a shot that the frame loop refuses is written in 10 bits too.
- [x] (2026-12-23) The master's own time (#820, in the 47th): the `.mp4` written by the engine, takes decoded once, the mix shared over threads. `C11`'s eleven-minute film, unchanged, is mastered again on the L4 in 0.44 s in place of 2.2 to 2.5; its sound takes 2.2 s in place of 3.5 when a line moves. One review, two findings, both taken. Not run on macOS yet.
- [x] (2026-12-24) On main: a film of shots (#799) and the quick master (#820) with the 47th; sound effects (#832), sound beside the picture (#840) and chunks of two Macs (#844) with the 48th; AAC in the process and the mix's rework (`D19`, #857) with the 49th. `C11` timed the five-minute film after an edit (`perf/c11/film-edit.md`, 1080p): 0.83 s for a picture, 0.84 to 0.91 s where the sound moves, 1.7 to 2.7 s on the 47th.
- [ ] (2026-12-25) Footage (`D20`), on `c7/footage` for the 51st: its first step is built, a generated clip's picture in a master, over the whole frame, on a surface and in a shader. `footage-check` compares finished frames with ffmpeg's own reading of the clip and holds on the L4: within 1 code over the whole frame and in a shader, within 2 of a still picture of the same frame on a board that turns in the light. 
- [ ] (2026-12-25) Footage's second step, on `c7/footage-files`: an author's own file (`D21`), `P.VideoMobject` and `P.VideoPaint`, also of a `scene.video` clip that stands where the author puts it, and the sound that goes with them. Schema 62.
- [x] (2026-12-22) `M5`'s peaks on the 8.91-minute video from nothing, at the `preview` preset on the L4 (resident memory; the frame cache is not written by `--encode`):

  | | daemon | client | ffmpeg | GPU | disk, the video included | time |
  |---|---|---|---|---|---|---|
  | 1920x1080 | 514 MB | 587 MB | 241 MB | 438 MB | 33 MB | 9.0 s |
  | 3840x2160 | 1,032 MB | 603 MB | 239 MB | 1,014 MB | 36 MB | 15.6 s |

  The client's is the mix, held whole: 8.91 minutes of stems, the track and its measures.
