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

- **D1 — The client assembles; the daemon only makes chunks.** Joining, mixing and captions need no device, so they run in the native `palladion` binary (`cpp/media`'s assembly library, which links no GPU code). The daemon's queue is held only for GPU work, a crash in a decoder or a muxer ends one client, and the same code serves a machine without Python. The Python runner starts that binary, so the sequence exists once.
- **D2 — ffmpeg does the containers and codecs, as a child process** (`FD12`'s boundary, the pinned binary). Measured on 2026-12-22 with the pinned 9.1: joining closed-GOP HEVC files by its concat reader with timestamps rewritten from the packet index gives packet `n` at exactly `n / rate`, and the joined file decodes to the chunks' own frames. In Matroska the clock is 1 ms, so a timestamp there is `n / rate` rounded to 1 ms, never accumulated. The rewrite holds only while nothing is reordered; B-frames would carry each packet's own offset.
- **D3 — The words travel in the package.** `NarrationClip` gains the spoken `text`, its `words` (code-point range and Flicks from the first sample, the lockfile's `speech.words`) and whether the timestamps are cue-grade. They are inside the package hash, because the caption file is an output that depends on them; no frame key moves. `C8`'s timeline table reads the same record. Refused at build: a range outside the text, words out of order, a time outside the audio.
- **D4 — One loudness pass, linear.** Every stem is placed at its solved start to the sample (48 kHz: 14,700 Flicks a sample, exact) and summed; the sum is measured (EBU R128) and takes one gain to the target, with a true-peak limiter behind it. No dynamic normalisation: it would change the balance inside a sentence. Defaults -14 LUFS and -1 dBTP, both settable. A silent sum takes no gain. The mix is exactly the picture's length.
  - Measured on the locked `circle_area` narration: -22.4 LUFS in, -14.5 out at a peak of -1.0 dB, with no shift through the limiter or through AAC (the muxer's edit list removes the 1,024 priming samples).
- **D5 — Captions are made at assembly from the words**, as WebVTT: at most two lines of 42 columns (a wide character counts two), broken at a sentence end first, then at a clause, then at the width. A caption starts with its first word and never overlaps the next. The text is what is spoken.
- **D6 — Nothing half-made is ever published.** Video and captions are written beside their targets and renamed, the video last, after its packet count, timestamps and audio length are read back and equal the plan's.
- **D7 — A chunk is a run of frames cut where a beat starts or ends**, found from the solved timing alone and by a rule that looks only at nearby beats, so an edit moves no cut outside its neighbourhood: a solved leaf boundary is a cut when no other lies less than a minimum before it, and a longer run is cut every maximum from its start. The two lengths are set from a measurement of what starting an encoder costs against what an edit re-encodes.
- **D8 — A chunk's key is `H(encode settings, preset key, its frames' frame keys in order)`, stored under the render epoch's directory** in the cache root, as the frame cache is. Within one epoch this is the address by render keys that `I3` asks for. Leaving the epoch out of the hash lets assembly accept a chunk another machine made for the same frames, when it is handed that machine's directory explicitly. Never looked up across epochs by itself.
- **D9 — A chunk job holds several chunks, each with its own sink, published at its own finish and in any order**; it returns after a bounded time and the client asks for the rest. A chunk is published when its sink finished and none of its frames was refused. Today's renderer runs them one at a time inside that shape. `C12`'s loop makes each chunk a stream, so several run at once and the L4's two encoders are both used; only the hand-over of frames is ported (agreed with palladion-e4, 2026-12-22). An edit-loop job therefore waits for one bounded chunk job, not for a master.
- **D10 — Clips are not drawn on the present renderer.** `C2` adds the image draw as a node on `C12`'s graph. What survives is built here: which source frame an output frame shows, the decode by blob and frame index into the clip's own planes with their tags beside them, the reference colour conversion the GPU pass is tested against, and the clip's audio. A decoded frame's identity is the blob, the source frame and the conversion's settings, never a hash of its pixels.

## Milestones

**M1 — One finished, captioned file.** What `C10`'s first video waits for.

1. *The assembly library* (`cpp/media/`, target `pld_media_assembly`): stems and mix (`D4`), captions (`D5`), join and mux (`D2`, `D6`).
2. *The words in the package* (`D3`; schema number from palladion-architecture-design).
3. *The commands:* `palladion master <package>` with no Python, and `scene.py --encode`, which gives the finished file. A scene without narration gets a file with no audio track and no captions. The daemon's `encode` job and `palladion encode` stay as they are: `C12` compares against them.

   Holds when: `examples/circle_area` gives a playable narrated file and captions on the Mac and the L4; a synthetic package of at least 8 minutes at 60 fps, its narration made of locked takes, gives one file whose frame count, length and audio length are exact, whose narration sits within one sample of its solved start in the decoded audio at the first and the last clip, and whose captions name every word once, in order; an interrupted run leaves the previous file whole.

**M2 — Chunks, reuse and resume.** `D7`, `D8`, `D9`; `palladion master` goes through them.

   Holds when: `A4`'s chunk bullet passes for HEVC and, bit for bit against raw frames, for FFV1; `A2`'s two incremental fixtures pass, counted in chunks encoded; a master whose daemon is killed partway is finished by its client, encoding only what was missing; a sheet asked for during a master waits for at most one chunk job. The store is bounded, and eviction never takes a chunk an assembly is reading.

**M3 — Workers and the second machine.** `palladion chunks <package> --frame-range A:B` encodes the chunks that start in the range, so ranges cut anywhere cover each chunk once; `palladion master --chunks DIR` takes what workers made.

   Holds when: `A4`'s shard-parity bullet and the assembly half of its second-machine bullet pass; chunks from the mini and from the MacBook join, and a join of chunks with different parameter sets is either decodable everywhere we test or refused by name.

**M4 — Media in, up to the draw** (`D10`).
   - Cadence: 30 into 60 shows each source frame twice; other rates take the nearest; a clip pinned at both ends whose slot is not its own length is retimed whole, never trimmed.
   - The decoded frame's interface is agreed with `C2` before it is fixed.
   - Learned interpolation (RIFE) is a per-clip option made ahead of the render as a new blob. It brings a dependency, so it is the last step here.

   Holds when: on the locked clips already in the store, each output frame's source index is right at both ends and in between, decoded colour matches `S4`'s supplied frames as `S4` measured it, and a clip's audio starts on its slot.

**M5 — The frame cache's bound** (`I3`): a size limit, eviction by last use under concurrent readers, and the disk and memory peaks on the 8-minute video that `A2` asks to be recorded.

Encode and end-to-end throughput are recorded at each milestone. `C8` reads `M1.2`; `C10` starts at `M1`.

## Waiting for C12

Not built here until `N2` and `N4` are on main: encoder sessions and several at once; the hand-off; repeated still pictures (palladion-e4's decoder findings on `c7/repeat-decoders`); 10-bit and dithered output; B-frames and software archival encoders, whose sinks would be written twice; `A2`'s fixtures again on the new keys; `NA4`'s finished-file rows. Drawing clips waits for `C2`'s image draw.

`C4`'s player test fixes the colour tags; until then a master carries `C1`'s provisional ones (BT.709 with the sRGB transfer). What an upload does with that transfer is worth a look with `C10`'s first video.

## Verification

- Everything without a device runs as `ctest` on Linux and macOS: the mix against sums computed in the test, caption rules on Latin and CJK text, the join on FFV1 and on a small committed HEVC stream, refusals by name for a missing or altered blob.
- What needs an encoder is a gate job in `ci/jobs.d/c7.toml` on `mac` and `l4`. Linux builds go to palladion-cpu.
- Each pull request gets one independent review at medium; this plan gets one before `M1.2` is offered.

## Progress

- [x] (2026-12-22) Grounded against main; `D9` and `D10` agreed with palladion-e4; `D3` agreed with `C8`.
- [ ] `M1`
- [ ] `M2`
- [ ] `M3`
- [ ] `M4`
- [ ] `M5`
