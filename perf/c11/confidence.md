# How far do these figures carry?

**A figure holds for its own shot within a few percent. For what the next author will write it gives the size, not the
number.** Thirteen shots by new authors took 2 to 16 times what our library's shots of the same subjects took, and
leaving out one shot of a family's four moves that family's figure by a tenth to a quarter in the second set, and by up to twice in the first.

| Seconds for five minutes | All its shots | Its quickest shot | Its slowest | Without any one of them |
|---|---:|---:|---:|---:|
| mathematics, 4 shots | 13 | 8 | 22 | 10 to 15 |
| science, 4 shots | 20 | 14 | 27 | 18 to 22 |
| 3D with light, 4 shots | 389 | 295 | 491 | 354 to 429 |

[The second set on the fiftieth](unseen-2.md) at 1080p, each scene's first video, with 3D's blur. So these figures tell a miss by twice from a
hit, and can't tell one by a fifth. The first set, which held heavier shots beside light ones, moved by up to twice. For somebody who makes one video the range says more than the sum. The illustrated film is one film and has no
range at all.

## What carries over, and what doesn't

| From | To | Does it carry? |
|---|---|---|
| a video | the same video again, host and tree unchanged | Within 4% one right after the other, but for one pair 7% apart. Between passes ten of twelve shots agree within a tenth and [two were 38 and 40% apart](unseen-1.md#how-it-was-read), so a figure that a decision hangs on is read twice |
| a later video of a scene | the first one, which is what somebody gets | Nearly, since the fiftieth: [mathematics 12 s, then 10; 3D 371, then 353](unseen-51.md). Before it no. [Why](unseen-1-48.md#the-first-time-takes-longer-and-it-is-what-one-gets) |
| a shot | the same shot after all the others, in one daemon | Ten of thirteen within a tenth, [two are 12 and 14% slower](unseen-1-48.md#shot-by-shot). A shot in 3D right after a heavier one takes [half as long again](used-daemon.md) |
| shots we tuned on | shots we didn't | Mostly: [4.2 times as fast against 3.3](renderer-transfer.md) |
| our library | a new author's scene | No: [2 to 16 times off](unseen-1.md) |
| shots known here for three landings | shots that nobody here has seen | [Flat lessons yes](unseen-2.md), 12 s and 13. 3D no: with lamps the same topics take two to five times as long as with baked light |
| 1080p | 4K | No fixed ratio: 1.0 to 3.9 times among the thirteen |
| a shot | a film of eleven | [From nothing yes, after an edit no](film.md) |
| a landing's figures | the next landing's | Not by themselves: twelve films by new authors took 11 s on the fifty-first and [29 on the fifty-second](wide-2.md#how-long-they-take), in the middle, one of them six times as long. So [whole films](landed.md) are made by both before one lands |
| the time of each pass on the card | the film's | Only while the card is busy. On the fifty-second it stood idle for up to three quarters of a film, and every pass's own time looked right |
| the daemon's own clock | what the user waits | No: [15 to 94% too fast](#how-much-faster-does-an-inner-clock-look) |
| the GPU's time for a frame | which way is quicker | [Wrong in six of nine choices](trials.md#how-much-can-a-repeatable-measurement-mislead) |
| a small picture | the best way to draw it at 4K | [Wrong at 15 of 53 places from 180 lines, at 5 from 1080](grid-transfer.md) |
| length of a shot | its time | [61% off on average](screen30/README.md#what-transferred), on the renderer before this one |
| a renderer's speed | its pictures | Asked separately, on [the same shots](renderer-quality.md) |

## What no figure here covers

- **4K of 3D under lamps.** The second set was read at 1080p.
- **Whether a 3D picture is right in every kind of scene.** Fourteen paused frames of four lit scenes and two moving stretches [are scored against exact ones](stretch.md), at 480 by 270.
- **Characters that act, and video cuts from generative models.** The library has none.
- **Other machines.** All of it is one kind of GPU, an NVIDIA L4 with 16 processors. Of a Mac there is [one shot](metal/README.md), on the renderer before this one.
- **Whether people see a difference.** For 3D [a model of the eye](stretch.md) says so now; no person has been asked, and the flat shots' figures are distances alone.

## How much faster does an inner clock look?

**Even the full daemon encode job overstates the file rate by
14.7–94.2% on these nine routes.** This job includes rendering, not
just compression. It is broader than GPU execution time, not a GPU
timer or a way to estimate one. [Replay](endpoints.py) the same positions
twice: divide by the sum of encode job intervals, then by the sum of
elapsed times from before Python through successful process exit after
file close, drain and manifest. Include every original, edit and hold.
Never average rates. Verification is a separate measurement.

| Silent 30 Hz shot | Route on original → edit | Pairs | Encode job positions/s | File positions/s | Overstatement |
|---|---|---:|---:|---:|---:|
| [Cube 1080p](cube4k/1080/receipt.json) | Redraw twice | 4 | 267.22 | 154.24 | 73.3% |
| Cube 1080p | Read/write twice | 4 | 174.99 | 118.39 | 47.8% |
| [Cube 4K](cube4k/2160/receipt.json) | Redraw twice | 4 | 129.42 | 95.69 | 35.3% |
| Cube 4K | Read/write twice | 4 | 54.00 | 47.07 | 14.7% |
| [Cue 1080p](cue-run/receipt.json) | Redraw twice | 6 | 418.84 | 215.68 | 94.2% |
| Cue 1080p | Write → redraw | 6 | 340.33 | 193.31 | 76.1% |
| Cue 1080p | Write → read | 6 | 300.12 | 179.29 | 67.4% |
| [Classroom 1080p](library/classroom/delivery/receipt.json) | Redraw twice | 4 | 376.17 | 199.62 | 88.4% |
| Classroom 1080p | Read/write twice | 4 | 201.98 | 137.28 | 47.1% |

Both clocks rank the policies the same way **within each trial**.
That does not make them interchangeable for planning. For the same
cube, the encode clock suggests that moving from 1080p to 4K costs
2.06× on redraw and 3.24× with cache writes. Through file close
the factors are 1.61× and 2.52×. The uncounted fraction of the work
doesn't stay constant as the picture gets larger.

Run `tools/env python3 -B -m perf.c11.endpoints`. These four trials
shared one boot and an exclusive hold on the replacement
`palladion-l4-spot2` on 2026-12-21. All validation and timing gates
passed with matching packages and decoded output per version; every
take was retained. Three different binaries, one per shot, so compare
policies within a shot, not machines or builds. HEVC, one shutter
step. The records reproduce the clocks, not the operator's isolation
attestation. The one original-only verification probe per trial adds
decode and verification work after close; for the 4K cube that changes
2.120 s to 18.082 s. Don't budget the verified endpoint from the table.

## Are the lessons we timed typical?

**Treat the timed Doppler lesson as a sustained-motion stress case
when generalizing.** On its source scene, nearly every pair changes
broadly. Even its *chapter* is unusually active for Physics 2. The
timed calculus recap goes the other way in absolute terms: almost
all changes are small. It still has seven times its chapter's rate
of broad motion.

Compare the **reference movies**, not the port or hardware files.
Use the same native luma definition at all three levels (not the
YUV union). The first two rows correspond to previously timed
identities; the other three are from the [science draw](panel/science.md).
Every pair stays in the denominator, including holds.

| Source scene | Broad pairs | Scene | Finished chapter | Finished series |
|---|---:|---:|---:|---:|
| Doppler listener | 1,095 / 1,109 | 98.74% | 52.53% | 7.03% |
| Separation recap | 27 / 1,438 | 1.88% | 0.25% | 0.71% |
| Impulse | 0 / 2,721 | 0% | 0.14% | 0.24% |
| Thin film | 37 / 1,206 | 3.07% | 3.64% | 7.03% |
| Squeeze | 178 / 1,932 | 9.21% | 12.44% | 5.77% |

Scene numerator: last **row** sum of `reference_to_port` in the
[earlier controls](panel/chain/controls.json) and the three new
motion records. Chapter and series: sum `y_broad` divided by sum
`pairs` in the [finished-file census](panel/chapter-motion.md).
Different cuts and compression can contribute, and a base scene
need not survive intact. A 14× disparity in a motion rate is **not**
a 14× rendering penalty. Keep the stress input, but don't use its
timing as the price of an average science frame.
