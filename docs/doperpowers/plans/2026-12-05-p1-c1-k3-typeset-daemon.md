# C1.K3 — Typesetting Library and Daemon: execution (2026-12-05)

> **Cites:** `docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md`, child `K3`. That section, and `FD3`, `FD13`, `FD14` and `FD15` there, are the design and the acceptance; this file is their execution and is kept current by `K3`'s executor. The composite has one writer, the `C1` design session: the C interface and the daemon protocol are read by other children, so their shapes go there before they land.

## Purpose

When `K3` is on trunk, C++ can hand the Rust library a batch of LaTeX equations, text and layout trees and get back glyph outlines with provenance and solved boxes, with layout that matches Manim CE's own output; and a warm `palladiond` answers measurement requests from a Python script, survives being killed at any instant, and is never confused with the daemon of another build.

## Progress

- [x] (2026-12-06) M1 — the typesetting library (gate `K3.a`), reviewed clean after two fix rounds (8a2f45d): `tools/gate run typeset-corpus unit unit-sanitize` green on the mini and the L4 at 14b615f. Public corpus 97.4% compiling (11,784 of 12,093; `S2` 97.4%), 98.8% of compiled strings fully attributed; zero panics, hangs or crashes on both corpora; provenance complete and byte-identical across processes on the 20 equations; `S2` section 8's flex and grid cases with first baselines. Latency per unseen equation, warm, one-request batches through the C call: L4 p50 0.52 ms, p99 1.4 ms; mini p50 0.14 ms, p99 0.5 ms (load average 8–10 from other sessions). Not built, reported: `\binom`'s delimiter size, matrix row spacing, `align*`'s spread columns.
- [x] (2026-12-07) M1b — no GPL font linked, reviewed clean after two fix rounds (e8ef143); `S2`'s second-registration figure 178 → 177 of 200 from Latin Modern's `e`–`V` kern, kept on the Phase 1 session's ruling; plus TeX's quote ligatures in `\text{}` and exact ink bounds in `Y6` (ABI 3). Latin Modern Roman 10 is the text face, through the font allowlist; its own pull request, before `K3.c`.
- [ ] M2 — the daemon shell, protocol and Python client (gate `K3.c`).
- [ ] M3 — the layout bar against Manim CE's output (gate `K3.b`). (2026-12-07) Holdout drawn once, before any scoring, by `layout/draw_manim.py holdout`: seed `20261209`, `S2`'s second-registration population rebuilt (16,593 strings, `S2`'s count, and `S2`'s 200 redrawn exactly with seed `20261207`), the 200 excluded (pool 16,393), `random.Random(20261209).sample(pool, 200)`; identity: SHA-256 of the 200 strings sorted and newline-joined `cd102fcfe02515e5c18adb34811db0bcd4c64fd14314533b1a0e20bced5cfaa4`. Scored once on this Mac, with the library as landed at c80cede (M3 changes no library code): **178/200 = 89.0%, under `FD15`'s 90%** by two strings (Outcomes). Beside it, the same build: `S2`'s registered 200, 177/200 = 88.5% (as at M1b); against LuaLaTeX, `S2`'s first-registration 200 (seed `20261206`) 158/200 = 79.0% and its third-registration holdout (seed `20261208`) 143/200 = 71.5%, re-measured after the review's fix to shaped advances with the same pass counts. The shortfall is not accepted (Phase 1 session, 30c7ddc): `K3.d` follows.
- [ ] M4 — the height class and cmr10's kerns, scored on a fresh holdout (gate `K3.d`); whole-branch review at `high`.

## Plan of Work

### M1 — The typesetting library (gate `K3.a`)

- **Goal and observable result:** `tools/gate run typeset-corpus unit unit-sanitize` passes on the Mac and the L4: coverage and hardening within `FD15`, provenance complete and deterministic on the 20 equations, the two layout cases of `S2` section 8 with first baselines; latency per unseen equation reported.
- **Interfaces it exposes:** `Y6`, the C interface: a batch of requests in, one result arena out, path arrays in em units with provenance and boxes, errors instead of panics.
- **Scope boundary:** no SVG import (`C2` adds it to this crate); no daemon.

### M1b — The font swap (ledger rule 028f9cb; its own pull request, before `K3.c`)

- **Goal and observable result:** no GPL-licensed font is linked into the engine. `typst-assets`' bulk fonts are off; every linked face is permissively licensed (`FD2`), and the faces typesetting may set text in are one allowlist: Latin Modern Roman 10 (GUST) and the patched math font. The Foxit PDF-fallback fonts that `typst-svg` links unconditionally stay linked, listed in the licence audit, and are not selectable. `\text{}` inside equations and the default family of `Text` requests are Latin Modern Roman 10 Regular, unmodified, pinned by hash in `deps.d/k3.lock` and never committed; only the patched math font is committed. A glyph the text face lacks yields an error or a flagged result rather than silent tofu, where that is cheap. Two measurements come before landing. First, `S2`'s second-registration figure (its already-drawn 200 strings against Manim's output, never `FD15`'s holdout), run with the old face and with the new one. Second, one image outside the repository (`~/.local/share/palladion-wave1/k3/`) comparing a `\text{}` sample in both faces, with the largest outline and advance differences over ASCII. If either moves, the numbers go to the composite's writer before landing: a visible change in the look is the owner's to judge.
- **Interfaces:** `Y6` unchanged in shape; regenerated baselines; the pull request lists the allowlisted faces' licences.

### M2 — The daemon shell (gate `K3.c`)

- **Goal and observable result:** the tests of `K3.c`: a daemon of another build is refused; two clients with different roots share one daemon, and a short job queued behind a long one neither times out into a kill nor is killed; two clients that find the daemon dead start exactly one; a kill at a random instant loses no cache entry and the next job is served; a hanging job ends in a restart; malformed frames are rejected; `measure` answers through the library.
- **Interfaces it exposes:** `Y8`: the framed protocol, the job-registration interface that `K9` adds jobs to, and the Python client.
- **Scope boundary:** the build, render and review jobs are `K9`'s; this milestone registers `measure` and `shutdown` only. No GPU device in the daemon yet.

### M3 — The layout bar (gate `K3.b`)

- **Goal and observable result:** the holdout of `FD15` scored against Manim CE's own output on this Mac, with the registered sample of `S2`'s second registration and the LuaLaTeX figures beside it, all in the report. The holdout is drawn once, with its seed, before the emitter is tuned further, and is never used to diagnose.
- **Interfaces:** none new.
- **Scope boundary:** the emitter's closed list of `FD13`; a rule outside it that the failures point to is reported, not built. A result below 90% is reported to the composite's writer with the failing classes and does not hold the other gates.

### M4 — Closing the layout bar (gate `K3.d`; Phase 1 session's decision 30c7ddc, after `K3.c`)

- **Goal and observable result:** `FD15`'s 90% met on a fresh holdout. (1) The height class diagnosed on `S2`'s registered second-registration 200, the development set, whose failures may be read. (2) The fix for that class built, and cmr10's exact kerns carried by a patched Latin Modern Roman 10, renamed, committed with the GUST licence text and a change notice (`FD2`). (3) A fresh holdout scored once: seed `20261210`, `S2`'s second-registration population and procedure, excluding `S2`'s 200 and the 200 of seed `20261209`, its identity hash committed before scoring.
- **Binding rules (the Phase 1 session's):** if the height group comes from one of `FD13`'s unbuilt items (`\binom`'s delimiter size, matrix row spacing, `align*`'s spread columns), that item is built; no font parameter is tuned until heights fit. From the seed-`20261209` holdout only its class counts carry forward; if diagnosis seems to need its per-string detail, stop and ask, never read it. A holdout whose results informed a change is not scored again.
- **Interfaces:** `Y6` unchanged in shape; the text face's file becomes the renamed patched face.

## Notes and pitfalls (advisory, provisional)

- **Port from `spike/s2` at `c709ff2`:** `spikes/s2/typeset/src/emitter.rs` (the provenance emitter), `texspace.rs` (the spacing model), `layout.rs`, the vendored `mitex-specs/`; `layout/patch_math_font.py` for the classic TeX script parameters; `layout/compare_svg.py` and `compare.py` for the two references; `provenance/check.py` and `equations.txt`; `harness/supervise.py` for the watchdog pattern; `malformed.jsonl` (our generator) and `equations.txt` are committed test data; `corpus/public.jsonl` is not (ledger rule d3189d0): it is the blob `ci/blobs/k3.json` names, read at `$PALLADION_GATE_BLOBS/public.jsonl`.
- **Build trap** (`S2` section 11): `mitex-spec-gen` needs the `typst` 0.15.1 command on `PATH` or silently falls back to an old prebuilt spec. (M1: the crate embeds a committed `mitex-specs/default-spec.json` instead; `regen_spec.py` regenerates it.)
- **Owner material never enters the repository.** The Tex cache is under `~/.local/share/palladion-manim-ref/`, `S2`'s run data under `~/.local/share/palladion-spikes/s2/runs/` (the second-registration population and its drawn sample are there). The layout job reads them in place and is skipped, loudly, on a machine without them.
- **Manim's reference is classic `latex` with Computer Modern Type 1 at 10 pt**; `S2` 3.3a records how baselines and ink boxes were taken, and that Typst picks the Book weight of New Computer Modern Math unless told otherwise.
- **Hang classes** (`S2` section 7): self-recursive macros need a budget inside the `mitex` fork; nesting depth needs a check before parsing; stack overflows begin near 15,000 nested braces on an 8 MB stack.
- **`taffy`** rounds to whole units unless rounding is disabled, and its leaf layout drops the first baseline (`S2` section 8).
- **The font's licence** decides whether the patched New Computer Modern Math must be renamed; check it before bundling.
- **Daemon identity and recovery:** many sessions and worktrees on this Mac will each run their own build; a socket keyed by build id keeps a test from talking to a stranger's daemon, and since identical builds do share one, jobs carry their roots, deadlines run from execution start, and only the executing job's client may kill (`FD14`).

## Acceptance & Verification

The gates `K3.a`–`K3.c` in the composite, with jobs in `ci/jobs.d/k3.toml`. Each milestone is reviewed before a consumer builds on it and lands as a pull request through `tools/land`. The branch ends with `doperpowers:review-code` at `high` over `K3`'s base to its head, limited to `K3`'s paths.

## Outcomes & Retrospective

**`K3.b`, the layout bar (M3, 2026-12-07).** Measured on this Mac with the production library through `pld-typeset-corpus items` (`layout/score_manim.py`, `layout/score_lualatex.py`); per-string results stay outside the repository.

- **The population.** `S2`'s second-registration population, rebuilt by `layout/draw_manim.py check`, has `S2`'s 16,593 strings, and `random.Random(20261207).sample` of it gives `S2`'s 200 exactly (strings, representative paths, substring ranges). It is what `S2`'s `compare_svg.py` applied: pairs from every video folder of the reference set (255 folders hold a Tex cache, every one created before `S2`'s draw and no file in them modified since), strings compiled in `S2`'s coverage run, whose harvest is the 229-video snapshot and the public corpus. Restricting the pairs to the 229 folders too gives 16,419 strings and does not reproduce `S2`'s draw, so the holdout is drawn from the 16,593. The exclusion follows `S2`'s third registration, which the same code reproduces: the drawn strings are removed from the sorted list and the seed samples what remains.
- **The holdout** (seed `20261209`, identity above): **178/200 = 89.0%**, bar 90%. 22 failures; by class, height 11, substring position 8, width 5, a substring missing 1; by string, height 10, position 6, width 3, width and height 1, width and position 1, position and missing 1. No production error. Six failures set text (Latin Modern drawn). Only these class counts carry forward from this holdout (M4).
- **Beside it, for information:** `S2`'s registered 200, 177/200 = 88.5% (width 7, height 9, position 15; 5 failures set text), as M1b measured. Against LuaLaTeX with `unicode-math` (`S2` 3.1's reference; terms identical to `S2`'s on all 200 of its first sample): the first registration's 200, 158/200 = 79.0% (`S2`: 87.5% with the extended emitter, 74.0% with the classic script parameters too), height 34, position 13, width 6; the third registration's holdout, 143/200 = 71.5% (`S2`: 91.0%, without the classic parameters), height 48, position 12, width 4. Height dominates both, in both directions, because LuaLaTeX reads New Computer Modern Math's OpenType script parameters and the bundled font carries classic TeX's (`S2` 3.3), so this reference no longer measures what Manim draws. A glyph's box takes its shaped advance, kerning included, as `S2`'s did (M3 review, fix round 1; the pass counts did not move).
- **Reading.** Two strings short of the bar, on a holdout that `S2`'s 88.0% and M1b's 88.5% predicted within a string or two. The cmr10-kern option of `FD13` could act only on the six failures that set text; M1b found it worth one string in 200 on `S2`'s sample. Reported to the composite's writer; the child is not held on it (`FD15`, M3).
