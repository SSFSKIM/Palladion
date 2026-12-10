# C6 — Materializer: Spend, Blob Store, Provider Adapters, Speech (2026-12-05)

> **Parent:** `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, child `C6`, `parent-pin: 1b969f2718f458d84bf19c8d50f5ea7db7a1dd3d (sha256:b8116f2eb05570bcd912b6bc72f7e5ce6ea7391b6fef545db3c3599892b7589e)`. Root: `docs/doperpowers/specs/2026-12-05-palladion-design.md` (`I2`, `I5`). Inherited findings: `docs/doperpowers/ledgers/2026-12-05-p1-s4-findings.md`. The child's section in the parent is the design; this document is its execution and settles only what that section leaves open. Evidence from real calls, spend and replaced mechanisms go to `docs/doperpowers/ledgers/2026-12-05-p1-c6-ledger.md`.

## Purpose

After this work, a scene script can declare narration, generated images and generated video, and one command turns those declarations into assets that are paid for once, never lost, and bound in git:

- `palladion-materializer` reads a **request manifest** (what the scene declares), spends through a ledger that survives crashes and lost replies, stores every delivered byte in a **blob store** with a durable remote (Cloudflare R2), and writes a **lockfile** beside the scene script that names each approved asset by hash.
- A fresh clone with an empty ledger and an empty asset cache hydrates the blobs the lockfile names and builds without spending.
- A narration utterance is locked as audio plus word timestamps in one entry, so a cue's timestamp is read from the lockfile and can never belong to a different take of the audio.
- Before anything is spent, every generation node has a placeholder plate, and the build runs.

Terms used below. **Asset id:** the stable name of one request slot in a scene (`narr/intro-010`, `gen/planet-pushin`). **Attempt:** one provider call for an asset at a tier. **Candidate:** a delivered asset not yet approved. **Pin:** what a lock entry records of the conditioning it answers (a fast key and a frozen blob per input). **Relay:** the always-on HTTPS endpoint that records provider callbacks.

## Progress

- [x] (2026-12-07) Residue grilled against `S4`'s findings and the environment; rulings `C6-D1`–`C6-D4` confirmed by the composite's session.
- [x] (2026-12-07) Execution document committed and merged to `main` (`cbb61ca`); buildability review folded (`fa2dbe3`).
- [x] (2026-12-07T03:20Z) M1 — Formats on trunk; interface-ledger entries recorded; speech fixture published for `C1`. Reviewed clean at `642ae78` (commits `87fd648`, fixes `49e27ad`, `642ae78`); fixture `python/palladion_materializer/fixtures/s4-narration/riemann.lock/`, audio `sha256:ab18e2ffcfa04134dbc7d56ff095403ae2bab2b58cccbb5a8e5583c2216e3a0c` local and in `palladion-blobs`. Merge to trunk is the design session's.
- [x] (2026-12-07T05:30Z) M2 — Core against the mock: blob store, ledger, tiers and records, conditioning, plates, closure. Reviewed clean at `e59aa2d` (build `28549c9`..`d4c1f32`, four fix rounds to `e59aa2d`); `A4` transport passed on the second Mac; real-R2 round trip, fresh-clone restore and presigned fetch pass under `-m real`.
- [x] (2026-12-07T10:13Z) M3 — Real providers, relay, R2, forced alignment. Reviewed clean at `ec30b7b` (first half `d1f4824`..`d036dd1`, speech `4e4a11b`..`ee7b458`, fix rounds to `ec30b7b`); CI job `ci/jobs.d/c6.toml` green on mac and linux; C6's codes in `cpp/ir/diagnostics/c6.toml`. Real spend: OpenRouter $0.49826, ElevenLabs 370 credits.
- [x] (2026-12-07) The project rule of `C6-D6` (`formats.find_project`, `PROJECT_NOT_FOUND`, `PROJECT_MISMATCH`) on trunk at `3847863`: pull request #35, reviewed in two rounds, carried at `bfb2b48` in the landing of #37.
- [x] (2026-12-09) M4 — Orchestration on `C1`'s trunk: `palladion-materializer run`, the two ports bound to `C1`'s command lines, the project checks, frames that show clips, `examples/circle_area` narrated for real (62 credits); gate `materializer`, `materializer-engine`, `examples` green on mac, l4 and linux at `a9e0f62`. Whole-branch review at `high` from `fa2dbe3`, with fixes in `8051d68` and `cbced03`.
- [x] (2026-12-10) On trunk at `e3bc502b` (the eleventh landing, 45 of 45 premerge nodes): pull request #121 at `161cd28b` (the `tex` entry, `validate_requests`, `LOCK_KIND_MISMATCH`, `lock push`), #132 at `124bc5cc` (M4, with the lock directory's creation fixed after the Linux gate found two processes meeting a directory without its header) and #125 at `3a92bd0f` (the daemon's memo of blob digests, `C6-D8`).

## Design

### Rulings on the residue

- **C6-D1 — Speech is not tiered and enters the lockfile on delivery.** Root `I5` puts tiers, go-ahead and approval on generation requests; root `I2` names speech (step 2) apart from image and video generation (step 8), and step 3 cannot run until speech is locked. A delivered speech asset is locked at once under the attempt cap and the ledger, with `approval.by = "policy:speech-auto"`. Every lock entry therefore carries an approval record naming its blob, and requiring a named approver on narration is one policy switch.
- **C6-D2 — Any named identity may give a go-ahead or approve.** The records are an audit trail and a deliberate separate act, not a trust boundary (owner's ruling on isolation, 2026-12-06; decided by the composite's session in the owner's place, 2026-12-07). The CLI requires `--by`, and approval requires the asset hash typed out.
- **C6-D3 — Acknowledgement and approval.** Root `I5` acknowledges a paid completion only after its blob is durable locally and remotely and its lockfile entry is durable, and admits a result to the lockfile only through an approval record. A delivered, unapproved image or video therefore stays an open journal row (state `DELIVERED`): its blob is durable in both places, and a receipt object in the remote names it, so the paid result is findable even if this host's disk dies before approval. The row closes when the lock entry is durable, or on an explicit reject that records who.
- **C6-D4 — The attempt cap counts per `(project, scene, asset id, tier)`** across prompt edits. It is declared with the request (default: draft 10, final 3, speech 10) and is not part of request identity. A final-tier go-ahead is scoped to `(project, scene, asset id)` and binds to the request hash and the effective final rendition (`C6-D6`), so an edited prompt or a higher resolution needs a new one, and one asset's go-ahead never releases another's.

### C6-D5. Package and boundaries (binding)

Everything lives under `python/palladion_materializer/` (its own `pyproject.toml`, source, tests, fixtures, the relay Worker's source) until `C1`'s build and CI exist. This child does not touch `python/palladion/`, `cpp/`, media decode or conform (`C7`), or lint severity (`C8`).

- `palladion_materializer.formats` (manifest, lockfile, canonical hashing, validation) and the local half of `palladion_materializer.blobstore` use only the standard library, because the authoring SDK imports them at build time. Provider, S3 and alignment dependencies are imported only by the code that needs them.
- Providers are the three of the Decision Record: OpenRouter video (`alibaba/wan-3.0`), OpenRouter images (`openai/gpt-image-2.6-flare`, `-sunburst`), ElevenLabs speech. An adapter is a class behind one interface (`capabilities`, `reserve_estimate`, `submit`, `poll`, `fetch`, `recover`), and the deterministic mock is one more adapter.
- State outside the repository: `$PALLADION_HOME` (default `${XDG_DATA_HOME:-~/.local/share}/palladion`) holds `ledger.sqlite3`, `journal/` and `blobs/`. Tests never touch the default location.
- No JSON floats appear in any format below. Fractional provider parameters are decimal strings (`"0.5"`). *Why:* request identity is a hash of canonical JSON, and float formatting is where canonical JSON breaks across writers.
- Times are integer Flicks (1/705,600,000 s) in fields named `*_flicks`, `t0`, `t1`. Blob ids are `sha256:<64 lowercase hex>`. Record times (`at`) are UTC ISO-8601 strings.
- On-disk JSON is written by one serializer: keys sorted, two-space indent, a container holding only scalars written on one line, UTF-8 unescaped, trailing newline. Any JSON parser reads it.

### C6-D6. Request manifest — `palladion.requests/1` (binding; consumed by `C1`, `C3`, `C10`)

The builder writes one manifest per build, as a build artifact (not committed). Every value is a constant: generation requests are baked sinks (root `I2`).

```json
{
  "format": "palladion.requests/1",
  "project": "calculus-series",
  "scene": "riemann",
  "requests": [
    {
      "id": "narr/intro-010",
      "kind": "speech",
      "origin": {"file": "riemann.py", "line": 42},
      "attempt_cap": 10,
      "spec": {
        "provider": "elevenlabs", "model": "eleven_multilingual_v2",
        "voice": "JBFqnCBsd6RMkjVDRZzb", "text": "Here is a curve, the graph of f of x equals x squared.",
        "language": "en", "seed": 42, "settings": {"stability": "0.5"}
      }
    },
    {
      "id": "gen/planet-pushin",
      "kind": "video",
      "tier": "draft",
      "origin": {"file": "riemann.py", "line": 118},
      "renditions": {"draft": {"resolution": "480p"}, "final": {"resolution": "1080p"}},
      "spec": {
        "provider": "openrouter", "model": "alibaba/wan-3.0",
        "prompt": "The camera slowly pushes in toward the ringed planet.",
        "duration_s": 5, "aspect": [16, 9], "audio": false, "seed": 7
      },
      "conditioning": [
        {"role": "first_frame", "source": {"kind": "render", "frame": {}}},
        {"role": "last_frame", "source": {"kind": "render", "frame": {}}}
      ]
    },
    {
      "id": "gen/nebula-sketch",
      "kind": "image",
      "tier": "draft",
      "spec": {
        "provider": "openrouter", "model": "openai/gpt-image-2.6-flare",
        "prompt": "Rough sketch of a nebula, flat vector shapes, no text.", "aspect": [16, 9], "background": "opaque"
      },
      "conditioning": []
    },
    {
      "id": "gen/nebula",
      "kind": "image",
      "tier": "final",
      "renditions": {"draft": {"quality": "low"}, "final": {"quality": "high"}},
      "spec": {
        "provider": "openrouter", "model": "openai/gpt-image-2.6-sunburst",
        "prompt": "Flat vector nebula background, no text.", "aspect": [16, 9], "background": "opaque"
      },
      "conditioning": [{"role": "reference", "source": {"kind": "asset", "id": "gen/nebula-sketch"}}]
    }
  ]
}
```

- **`id`** matches `^[a-z0-9][a-z0-9._-]*(/[a-z0-9][a-z0-9._-]*)*$`, at most 200 characters, unique in the scene, stable across builds. No segment ends in `.json`: the id is a path, and `x.json` is an entry file's own name, so `gen/x` and `gen/x.json/y` would need one path to be both a file and a directory. *Why the grammar:* the id is a path inside the lockfile directory, a CLI argument and a remote key, and macOS file systems fold case.
- **`project`** comes from one committed file and from nowhere else. `palladion.json` at the project root holds `{"format": "palladion.project/1", "project": "<id>"}`, the id being one segment of the id grammar; other keys belong to whoever adds them through the interface ledger. The project of a scene is named by the nearest ancestor of its script that holds the file; the walk ends, and the build refuses with `PROJECT_NOT_FOUND`, at a repository root (a directory holding `.git`, as a directory or a worktree's file) or the file-system root, and a file that is malformed, is not a regular file, or is named `palladion.json` in any other letter case is refused where it is found, never skipped for one higher up (a case-folding file system would read the misspelt one and a case-sensitive one walk past it). The script's real path is what is walked, so a scene reached through a symlink has one project. There is no environment override, and the file is not checked against git: a project builds before its first commit, and the file is reviewed like the lock. *Why:* the ledger key is `(project, scene, asset, tier)`, so a value that can differ between shells, CI jobs or worktrees gives one scene two keys, and then the cap restarts, an attempt in flight is not joined and a locked take is not adopted: it is bought again. `formats.find_project` is the one implementation; the SDK calls it.
  - The directory holding the file is the **project root**, the one `resolve_asset` judges "outside the project" by (`C6-D8`).
  - `<scene>.lock/lock.json` is a copy and the project file the truth: a lock directory naming another project, or a scene other than the script's stem, is refused (`PROJECT_MISMATCH`) by the build and by the materializer before any reservation; a lock directory that holds entries and no `lock.json` is `LOCK_INVALID`, since nothing states whose they are, while one that holds nothing (dot files apart) is adopted by the first write. A new lock directory appears with its `lock.json` already in it (built beside it as `.<scene>.lock.<16 hex>.tmp` and renamed in), so a process starting beside its creator never meets it without one. A project id is a plain segment, as in `lock.json`: the rule against a `.json` ending is for asset ids, which are paths of entry files. A rename changes the project file and every `lock.json` under it in one commit, with no attempt open.
  - A build needs the project only when the scene has something it scopes: a request, a file reference, or a lock directory. A scene with none of these needs no project file and writes no manifest. `<out>/requests.json` is always the current build's: a build that writes none removes one left by an earlier build, because the materializer spends from that file. A scene with a lock directory and no requests left writes a manifest with an empty `requests`.
  - Two rules the file cannot enforce: the id is distinctive among the repositories that share a host's ledger, and scene script stems are unique within a project. The materializer refuses a second lock directory for one `(project, scene)` by remembering each scene's lock directory relative to the project root.
- **`kind`**: `speech`, `image`, `video`. **`tier`**: `draft` or `final`, on `image` and `video` only: the tier the script wants bound now. **`renditions`**: the per-tier provider parameters (resolution on Wan 3.0, `quality` on images); omitted ones take the adapter's defaults (480p / 1080p; `low` / `high`).
- **`spec`** is what the asset depicts or says. **`conditioning`** lists inputs in order: `role` is `first_frame`, `last_frame`, `reference` or `reference_video`; `source.kind` is `render` (a frame the daemon renders; `frame` is `C1`'s descriptor, handed to the daemon as the request gives it and never rewritten here: `{"v": 1, "frame": N}` or `{"v": 1, "anchor": "<asset id>", "edge": "start"|"end", "offset": K}`, see `C6-D10`), `blob` (`{"kind": "blob", "blob": "sha256:…"}`) or `asset` (the bound output of another request in the scene, which orders generation as a DAG).
- **Request identity:** `request_hash = "sha256:" + sha256(canonical(identity))`, where `identity = {"kind", "spec", "conditioning": [{"role", "kind"} …]}` and `canonical` is `json.dumps(identity, sort_keys=True, separators=(",", ":"), ensure_ascii=False)` encoded as UTF-8. Only the library computes it; it is stored wherever it is needed. `tier`, `renditions`, `attempt_cap`, `origin` and the content of conditioning sources are outside identity.
  - *Why the tier is outside:* a draft is a cheaper rendering of the same request (root `I5`).
  - *Why source content is outside:* a conditioning frame's descriptor may change with no change of pixels (a beat shifted by whole frames), and root `I5` gives conditioning content its own two-step check (`C6-D10`) instead of immediate staleness.
  - *Why cue markers are outside:* the builder strips them before it writes `text`, so moving a cue never re-synthesizes.
- **Submission identity:** `submission_hash` is the same hash over `{"request_hash", "tier", "rendition", "inputs"}`, where `rendition` is the effective parameters of the tier after defaults and `inputs` is the list of frozen conditioning blob ids actually sent (`C6-D10`). It answers "is this the same provider call": two worktrees whose conditioning frames differ visibly have one `request_hash` and two `submission_hash`es. A go-ahead binds to `{"request_hash", "rendition"}` without `inputs`, so a re-render that leaves the frame visibly unchanged does not void it.
- Validation happens before any reservation and rejects what the provider would reject (`S4`): `last_frame` without `first_frame`; frames together with references; a reference video on a model that has none; a duration outside whole seconds 2–30; `eleven_v3` without forced alignment requested.

### C6-D7. Lockfile — `palladion.lock/1` (binding; consumed by `C1`, `C3`, `C7`, `C9`, `C10`)

The lockfile of scene script `<scene>.py` is the directory `<scene>.lock/` beside it, committed to git, with one file per asset:

```
riemann.lock/
  lock.json                         {"format": "palladion.lock/1", "project": "calculus-series", "scene": "riemann"}
  assets/narr/intro-010.json        one entry per asset id; the id is the path
  assets/gen/planet-pushin.json
  imports/refs/planet-sketch.json   one entry per imported file, keyed by its logical name
  tex/<64 hex of the key>.json      one entry per externally typeset equation
```

*Why a directory:* parallel worktrees lock different assets and merge. With one file per asset, git merges them with no conflict unless both sides changed the same asset, and each asset's binding has its own history. It also makes root `I5`'s monotonic merge structural: a lock operation writes exactly one entry file, atomically, and its only input besides the new entry is that file's current content. No operation rewrites the directory from ledger state, and none removes an entry except an explicit `lock prune`.

A speech entry (audio and word timestamps locked as one asset):

```json
{
  "kind": "speech",
  "tier": "final",
  "rendition": {"output_format": "pcm_24000"},
  "request_hash": "sha256:…",
  "request": {"kind": "speech", "spec": {"…": "the identity object, verbatim"}, "conditioning": []},
  "blob": "sha256:…",
  "size": 2712878,
  "media": {"container": "wav", "codec": "pcm_s16le", "sample_rate": 24000, "channels": 1, "samples": 1356417, "duration_flicks": 39878659800},
  "speech": {
    "timestamps": {"source": "provider", "trust": "cue", "aligner": null, "lexicon": null},
    "alignment_blob": "sha256:…",
    "words": [
      {"c0": 0, "c1": 4, "t0": 0, "t1": 163699200, "w": "Here"},
      {"c0": 5, "c1": 7, "t0": 196862400, "t1": 254016000, "w": "is"}
    ]
  },
  "approval": {"by": "policy:speech-auto", "at": "2026-12-07T10:00:00Z", "blob": "sha256:…"},
  "go_ahead": null,
  "provenance": {
    "provider": "elevenlabs", "account": "elevenlabs:studio", "attempt": 1,
    "client_request_id": "pldn-b661c6702d944beca1aeab84e79cd978",
    "provider_ids": {"request-id": "…", "history-item-id": "…"},
    "cost": {"amount": "882", "unit": "credits"},
    "delivered_at": "2026-12-07T09:59:58Z", "generated_request_hash": "sha256:…", "generated_rendition": {"output_format": "pcm_24000"}
  }
}
```

- `blob` is a WAV file: the provider's PCM under a fixed 44-byte header, so the blob describes itself to `C7`'s mux and to a person. `alignment_blob` is the provider's reply alignment (or the aligner's output) as delivered.
- `words` are the whitespace-delimited tokens of `request.spec.text`. `c0`, `c1` are the half-open range of the token in code points. `t0` is the start of its first letter or digit and `t1` the end of its last, in Flicks from the first sample of `blob`. A cue is scheduled at the `t0` of the word containing its character offset.
- `timestamps.source` is `provider` or `forced_alignment`; `trust` is `cue` or `caption`. Only `cue` may schedule visual events (`C6-D11`).

A video entry differs in `media`, and adds `conditioning` and a real approval and go-ahead:

```json
{
  "kind": "video",
  "tier": "final",
  "rendition": {"resolution": "1080p"},
  "request_hash": "sha256:…",
  "request": {"kind": "video", "spec": {"…": "…"}, "conditioning": [{"role": "first_frame", "kind": "render"}, {"role": "last_frame", "kind": "render"}]},
  "blob": "sha256:…",
  "size": 5241113,
  "media": {
    "container": "mp4", "codec": "h264", "pix_fmt": "yuv420p", "width": 1920, "height": 1080,
    "frame_rate": [30, 1], "frames": 150, "duration_flicks": 3528000000,
    "colour": {"matrix": "bt601", "range": "limited", "transfer": "srgb", "primaries": "bt709", "tagged": false},
    "audio": null
  },
  "conditioning": [
    {"role": "first_frame", "kind": "render", "key": "<render key>", "blob": "sha256:…", "width": 1920, "height": 1080},
    {"role": "last_frame", "kind": "render", "key": "<render key>", "blob": "sha256:…", "width": 1920, "height": 1080}
  ],
  "approval": {"by": "owner", "at": "…", "blob": "sha256:…"},
  "go_ahead": {"by": "owner", "at": "…", "request_hash": "sha256:…"},
  "provenance": {"provider": "openrouter", "account": "…", "attempt": 2, "client_request_id": "pldn-…", "provider_ids": {"job": "gen-vid-…"}, "cost": {"amount": "0.60", "unit": "USD"}, "delivered_at": "…", "generated_request_hash": "sha256:…", "generated_rendition": {"resolution": "1080p"}}
}
```

- **Delivered bytes are never rewritten.** `blob` is exactly what the provider returned, so the hash an approver names is the hash of what was delivered. What `S4` found the files do not say about themselves (BT.601 limited-range pixels with no tags; alpha 254 standing for opaque in transparent PNGs, recorded as `media.alpha = {"mode": "straight", "snap_at": 254}`) is recorded in `media`, measured at ingest, and applied by `C7` and `C2` on decode.
- `request`, `request_hash`, `rendition` and `conditioning` are the pin: what the entry is checked against. `provenance.generated_request_hash` and `provenance.generated_rendition` are what the provider was actually asked, and never change. Pin and provenance differ only after an accept (`C6-D10`).
- `conditioning[i].key` is the fast key (the render key of a `render` source, the blob id of a `blob` or `asset` source). `conditioning[i].blob` is the frozen input: for an image input, a PNG of exactly the pixels sent at the final rendition's size, with its `width` and `height`; for a `reference_video`, the video blob itself, with no `width` or `height`. A `render` pin may also carry `frame` (the descriptor as the request gave it) and `index` (the frame index the daemon resolved it to when the frame was frozen). Both are a record for whoever reads the entry: no check compares them and neither is part of request identity (ruling of the composite's session, 2026-12-09).
- **A `tex` entry** binds the output of external TeX for one equation (`MathTex(engine="tex")`, `C3`'s V6), so that a machine without TeX builds from the lock. It lives at `<scene>.lock/tex/<64 hex of the key>.json`:

  ```json
  {
    "kind": "tex",
    "key": "sha256:…",
    "request": {
      "source": "the body exactly as TeX is given it for this one equation",
      "preamble": "document class and preamble",
      "template": "the TeX wrapper, environment included",
      "arguments": {"compiler": ["latex", "-output-format=dvi"], "dvisvgm": ["--page=1", "--no-fonts"]}
    },
    "blob": "sha256:…", "size": 4096, "media_type": "image/svg+xml",
    "toolchain": {"latex": "…", "dvisvgm": "…"},
    "by": "…", "at": "2026-12-09T10:00:00Z"
  }
  ```

  - `request` has exactly these four members: three strings (`source` not empty) and `arguments`, which has exactly `compiler` and `dvisvgm`, each a list of strings in the order passed, `compiler` beginning with the program's name (a bare name: a path to it is refused), neither holding a file name, a path or anything of the host. `key` is the identity hash of the whole `request` in the canonical form of `request_hash`, computed only by this library. *Why the arguments are their own member (ruling of the composite's session, 2026-12-09):* what was asked of the tools is in the key; which versions ran is `toolchain`, a flat object of strings that is recorded and compared by no reader; and `template` stays readable as TeX.
  - `blob` is the page's SVG exactly as dvisvgm wrote it; it is never re-serialized, so outlines read from a committed blob are stable.
  - It is honoured as every entry is (the blob in the local store at its size). There is no ledger row, approval, attempt or remote in its write: nothing is spent, and typesetting works offline. *Why not an asset or an import entry:* asset entries carry spend, and import entries are keyed by a person's name with no request to check against.
  - **Create-only.** `write_tex` leaves an existing entry for the key in place and returns it, even when a fresh typesetting produced other bytes: another TeX version sets slightly different outlines, and the lock is the truth. Only a deliberate re-materialization (`replace`) moves a binding.
  - The SVG blobs are build-time inputs, like alignment blobs: no package names them, so the render closure does not carry them. A machine that builds without TeX hydrates them from the remote, and a test fixture commits them beside its lock.
- An import entry is `{"blob", "size", "media_type", "by", "at", "source_name"}`. `import` needs a configured remote and writes the entry only after the push is complete. `source_name` is machine-neutral: the path relative to the scene's directory, or `~/…` when the file is under the home directory and the scene is not, so no home directory enters a committed file. An outside file is found by that recorded form or by logical name through `resolve_import(name, lock)`.
- A reader honours an entry only if `approval.blob == blob` and the blob exists locally and matches its hash; otherwise the entry is rejected with `LOCK_BLOB_MISSING` or `LOCK_BLOB_MISMATCH` (it hydrates first when a remote is configured). The digest is checked when a blob enters the store, by `lock verify`, and by the daemon when it closes a package; a build between those checks existence and size, since a blob enters only by verified rename.

### C6-D8. Blob store (binding: the on-disk layout is read by the daemon, which runs no Python)

- **Local layout:** `<root>/sha256/<first two hex>/<64 hex>`, the file's bytes and nothing else, mode `0444`. A blob appears only by atomic rename of a fully written and flushed temporary file from `<root>/tmp/` (`F_FULLFSYNC` on macOS; file and directory `fsync` on Linux), and is never modified afterwards: the daemon maps blobs read-only (`C1`'s condition). A corrupt blob is replaced by rename, never repaired in place.
- **Root:** `--blob-root` where a tool takes one, else `$PALLADION_BLOB_ROOT`, else `$PALLADION_HOME/blobs`. The daemon uses the same rule without Python.
- **Digests and keys:** a blob reference anywhere (IR, package, lockfile) is the SHA-256 of the bytes, so the store's layout never enters a frame or render key. The daemon checks the existence and digest of every blob a package names when it closes the package, not on each read. It remembers in memory the digest it computed for a blob file, keyed by the file's device, inode, size, modification time and change time, and for a file whose key it holds it compares the remembered digest with the id the package names instead of hashing again. A digest is remembered only for a file whose modification and change times are both older than the start of its hash by a margin of a second (git's racy-clean rule: a change time's clock is coarse, so a write landing in the same tick as the hash would leave the key unchanged); a blob used right after it was written is hashed again on the next build. Nothing is remembered for a file whose change time has no nanosecond part: where a file system records whole seconds, a backward clock step can repeat a change time on a reused inode, so its blobs are hashed on every build, as before the memo. *Why that is sound:* a blob is never modified in place and is replaced only by rename, so other bytes at a path are another inode, and a file that reuses a freed inode has a new change time, which nothing can set back, so equal size and modification time cannot fake a match. The memo is not persisted; a restarted daemon hashes each blob once more, which costs less than one more file to trust. Decay of the disk under an unchanged inode is outside it: `lock verify`, closure export and every entry into a store hash in full. The code is `blob_stage` in `cpp/daemon/jobs/src/build.cpp`, `C1`'s path, changed by this child's pull request with `C1` reading the hunk; before it, every build hashes every blob it names, which is linear in their bytes on each edit. A streaming hash was weighed and rejected as the remedy: it lowers memory, not time. Engine-internal keys (BLAKE3-256, `C1`) never enter this store; a render key is an opaque string here.
- **Remote layout:** object key `sha256/<64 hex>` in the bucket; receipts under `receipts/<project>/<scene>/<asset id>/<client_request_id>.json`. The remote is an S3 endpoint (R2 in production: `https://<account>.r2.cloudflarestorage.com`, region `auto`, bucket `palladion-blobs`) or a directory with the same key layout (tests, air-gapped transfer). *Why S3 keys and not a Worker binding:* the Decision Record's presigned URLs for reference-video conditioning need SigV4, the stock client gives multipart and checksums, and CI runs the same client against a local S3 fake.
- **Operations:** `put(path|bytes) → id`, `get(id) → path`, `verify(id)`, `push(ids)`, `hydrate(ids)`, `presign(id, ttl)`. `push` is complete for a blob only when the remote reports an object of the same size whose SHA-256 the remote verified on upload or a read-back confirms. `hydrate` verifies the hash before the rename.
- **Closure:** the blobs a render reads. From M4 that is exactly the blob references of a `.pldn`, which include in-project files the build put into the store with no import entry; before a package exists it is each lock entry's `blob` and every import. `closure export <dir>` writes that set in the local layout plus `MANIFEST.sha256` in `shasum -a 256 -c` format, so a machine with no Python verifies it. `closure push` sends the same set to the remote, for render nodes that hydrate. Frozen conditioning inputs and alignment blobs are pushed when they are made and hydrated on demand; a render does not read them.
- **Imports:** `import <file> [--as <name>]` puts the file, pushes it, and writes `imports/<name>.json`. `resolve_asset(path, project_root, lock)` is the one function the SDK calls for a file reference: a path inside the project is put into the local store and returned by hash; a path outside it resolves only through an import entry and otherwise raises `ASSET_NOT_IMPORTED` at build time.

### C6-D9. Ledger and attempt state machine (binding)

One SQLite database, WAL mode, every transition its own `BEGIN IMMEDIATE` transaction, synchronous and full-fsync settings such that a committed transition survives power loss. Spend is accounted per `(provider account, budget period)`: the account is a configured label (`"<provider>:<label>"`, kept in configuration under `$PALLADION_HOME`), which is what a lock entry's `provenance.account` carries; the key-fingerprint form `"<provider>:" + sha256(key)[:12]` is a fallback only the local ledger holds and never enters a committed file. *Why:* the repository is treated as public, so nothing that identifies the owner's accounts (account ids, endpoints, hostnames, key fingerprints) is committed; endpoints and the relay URL likewise come from the environment or `$PALLADION_HOME` configuration, never from committed defaults; the period is the UTC calendar month of the reservation. An attempt keeps its id, its client request id and its period for life.

| State | Entered when | Next |
|---|---|---|
| `RESERVED` | the reserving transaction commits | `SUBMITTING`; abandoned if a restart finds it here (no call was made; it does not count) |
| `SUBMITTING` | committed immediately before the provider call is sent (a restart cannot tell this from "sent and accepted", so it is an unknown outcome) | `SUBMITTED`, `FETCHED`, `FAILED`, `UNKNOWN_PENDING_RECONCILE` |
| `SUBMITTED` | the provider's job id is stored (asynchronous providers) | `FETCHED`, `FAILED` |
| `UNKNOWN_PENDING_RECONCILE` | the reply was lost, timed out or `5xx`, or a restart finds `SUBMITTING` with no journaled reply | `SUBMITTED` or `FAILED` by recovery through the client id; otherwise only by `resolve` with `--by` |
| `FETCHED` | the result is in the local blob store and the row names its hash | `DELIVERED` |
| `DELIVERED` | blob and receipt are durable in the remote; cost settled from the provider's usage | `LOCKED`, `REJECTED`, `SUPERSEDED` |
| `LOCKED` | the lock entry naming the blob is durable (terminal; acknowledged) | — |
| `REJECTED` / `SUPERSEDED` | a named identity declined it / another attempt of the asset was locked (terminal) | — |
| `FAILED` | the provider reported failure, or a reply proved nothing was created (terminal; reservation released) | — |
| `LOST` | a person resolved an unknown outcome as charged and unrecoverable (terminal; cost recorded) | — |
| `ABANDONED` | a `RESERVED` row whose process died before any call (terminal; it does not count) | — |

**Reservation** is the linearization point of "at most one provider call". In one transaction, for `(project, scene, asset, tier)` and a `submission_hash`, the first rule that applies decides:

1. any attempt of the asset in `UNKNOWN_PENDING_RECONCILE` → refuse (`UNKNOWN_PENDING_RECONCILE`);
2. an attempt of this asset and tier in `RESERVED`–`FETCHED`: same `submission_hash` → return that attempt (the caller waits on it; no new call); different → refuse (`ATTEMPT_IN_FLIGHT`);
3. unless the caller asked explicitly for a new take (`--regenerate`): an attempt with this `submission_hash` in `LOCKED` → return it for adoption (its recorded entry is written into this checkout's lock directory; no call); one in `DELIVERED` → return it as a candidate awaiting approval (no call). *Why:* an ordinary rerun, or a second worktree that has not merged the first one's lock entry yet, must not buy the same thing again;
4. attempts of this asset and tier that count ≥ cap → refuse (`ATTEMPT_CAP_EXCEEDED`). An attempt counts when it reached `SUBMITTING`, unless it ended `FAILED` on proof that the provider created nothing (a `4xx` at submit, a connection that never opened); a job the provider created and then failed still counts. *Why:* a refusal that costs nothing must not use up a take, and such a loop spends nothing; retries of proven non-creations are still bounded inside one invocation. When this checkout's lock entry for the asset is of this same tier, its `provenance.attempt` is a floor on the count, so an empty ledger does not restart it; an entry of another tier is no floor;
5. `image` or `video` at `final` with no go-ahead record for this `request_hash` and rendition → refuse (`GO_AHEAD_REQUIRED`);
6. otherwise insert `RESERVED` with a fresh `client_request_id` (`pldn-<32 hex>`), the reserve estimate, and the lock directory the invocation runs against.

An image or video whose bound entry is `STALE_CONDITIONING` is never passed to reservation by a plain run: it needs `--regenerate` or `accept` (`C6-D10`).

**Rules that hold in every state:**

- **No automatic resubmission.** Only a reply that proves the provider created nothing (a `4xx` at submit, a connection that never opened) moves an attempt to `FAILED`. Everything else unknown stays unknown.
- **The reply is journaled before it is interpreted.** A synchronous provider's reply body is flushed to `journal/<attempt id>` before any parsing, and a restart that finds `SUBMITTING` with a complete journaled reply continues to `FETCHED`. That narrows loss on providers with no recovery path to a reply that never reached this process.
- **Resume is free.** Every invocation first walks open rows forward (poll, fetch, push, receipt, lock entry for approved rows) and makes no provider call that can charge.
- **Lock entries have one write path.** One journaled compare-and-write path writes `assets/<id>.json`, taken by lock (an attempt in `DELIVERED` with an approval record whose `blob` equals the attempt's blob; `APPROVAL_HASH_MISMATCH` otherwise), adoption (an attempt in `LOCKED`) and accept (an existing entry, no attempt; `C6-D10`); nothing else writes an entry. Each write is conditioned on the exact predecessor bytes its decision read.
- **A lock write is journaled as an intent before the file is touched:** the absolute path of the target lock directory (the checkout the approving or reserving invocation ran against), the digest of the entry to write, and the digest of the entry file it expects to replace (or its absence). Replay recognises an already-written entry by its digest and commits `LOCKED`; replaces only the expected predecessor; and when the target is missing or holds anything else, leaves the row pending (`LOCK_WRITE_PENDING`) until `approve` is rerun against a named checkout. *Why:* the ledger is shared by worktrees, so a restart in another checkout must neither write the entry there nor overwrite a binding that diverged.
- **Approval and go-ahead records** are ledger rows (`by`, `at`, and the blob or the request hash they bind) and are copied into the lock entry they lead to.
- **One host per provider account** is the supported arrangement (root `I5`); the ledger does not claim pay-once across two hosts.
- **Provider concurrency** (ElevenLabs allows two requests in flight on this plan) is enforced in the reserving transaction per account, because parallel worktrees share the account.

**Recovery class per provider** (`S4`):

| Provider | Lost reply | Mechanism |
|---|---|---|
| OpenRouter video | recovered by client id | the relay (`C6-D12`); the job id it yields is confirmed against OpenRouter (`/videos/{id}`, and `/generation?id=` echoing the client id as `session_id`) before it is bound |
| OpenRouter images | `UNKNOWN_PENDING_RECONCILE` for a person | none exists; `resolve --not-created` or `--charged-lost`, with `--by` and a note |
| ElevenLabs speech | recovered through speech history; otherwise `UNKNOWN_PENDING_RECONCILE` for a person | none by client id. Built in M3 (the key gained History read) and tested with a real discarded reply: a history id the journaled reply carries is bound directly; otherwise exactly one item with the exact text, voice, model, output format and settings, dated from 2 s before the floor of the attempt's `SUBMITTING` second, outside any rival attempt's window (re-checked inside the binding transaction), with one history item never settling two attempts. The item keeps the alignment, but its end field holds each character's duration. No match, several, or a permanently unusable item leaves the attempt to a person; absence from history is never proof of non-creation |

### C6-D10. Tiers, binding status, conditioning staleness (binding)

- **Tiers:** on Wan 3.0 the draft is 480p and the final 720p or 1080p; on images the draft is `quality: low` and the final the declared quality. A draft never predicts the final's pixels (`S4`), so approval is always of a delivered blob. Draft candidates need approval to be bound like any other; a draft-tier entry bound where the manifest wants `final` is reported as `DRAFT_ASSET_BOUND`.
- **Binding status**, computed by one function the SDK and the CLI share, never stored: `PLACEHOLDER` (an image or video with no entry), `UNBOUND` (a speech request with no entry answering its `request_hash`), `LOCKED`, `STALE_CONDITIONING` (the entry is still bound and the build continues), or rejected: `LOCK_BLOB_*`, or `LOCK_KIND_MISMATCH` when the id's entry is of another kind than the request (an image locked where the script now declares a video or a narration). *Why that is neither stale nor unbound:* stale would bind one kind's blob as the other, and unbound would let the next take replace a sound entry; the author removes the entry or uses another id.
- **Speech has no stale state.** A speech entry is bound only to the exact `request_hash` it was synthesized for, because its words index that text; an edited utterance is `UNBOUND` and step 2 synthesizes it under the cap. `accept` refuses speech.
- **Staleness** (root `I5`), for an image or video lock entry against the current manifest:
  1. `request_hash` differs, or the entry's tier is the wanted tier and its `rendition` differs from the effective one (a parameter change) → `STALE_CONDITIONING` at once.
  2. Otherwise, per conditioning input: the current fast key equals `conditioning[i].key` → fresh, with no rendering.
  3. Otherwise the current pixels are obtained (the daemon renders the frame; a blob is decoded) and compared with the frozen blob by the perceptual comparison of root `I5`. Visibly unchanged → fresh, and the equivalence is remembered locally so the next build takes the fast path; the lock entry is not touched. Visibly changed → `STALE_CONDITIONING`. A `reference_video` has no perceptual path: a different blob id is stale.
- **Exits, each explicit:** regenerate under the tier rules; or `accept <asset> --by`, which freezes the current conditioning frames (durable locally and remotely first), rewrites the entry's `request`, `request_hash`, `rendition` and `conditioning` to the current ones, and adds `{"by", "at", "from_request_hash"}` to the entry's `accepted` list. Accept changes neither `blob`, `approval` nor `provenance`, and creates no attempt.
- **None of this spends:** the staleness check and accept have no code path to an adapter.
- **Perceptual comparison:** tile-wise PSNR on the 8-bit display-encoded frame. Its thresholds are fixed by fixtures that this child commits: identical frames and a uniform one-code-value shift (48.13 dB) must pass; a small displaced object and a visible regional colour change must fail. As built: 32 px tiles, minimum tile PSNR 40 dB (advisory; the fixtures bind). `C9` compares frames across hosts with the same root-`I5` mechanism and should share these fixtures.
- **A conditioning frame and the clips it shows** (rulings of the composite's session on `C1`'s shape, 2026-12-09). For each descriptor `palladion keys` prints a row `{"frame": <the descriptor as given>, "index", "within", "frame_key", "render_key"}`: `index` is the frame the daemon resolved the descriptor to, and `within` lists the asset ids of the generated clips whose solved span holds that frame. A row without `index` or `within` is read as an older daemon's: no index recorded, within nothing.
  - **The render key alone decides** reuse and staleness (steps 2 and 3 above). The descriptor's text and the resolved index are recorded on the pin (`C6-D7`) and decide nothing: an anchor moved to a frame of the same render key spends nothing, and a renamed asset id stales nothing.
  - **Dependencies.** A frame within clip `B` shows `B`, so the request it conditions depends on `B`'s output exactly as an `asset` source naming `B` does: it waits until `B` is bound, and is then frozen from a build that shows the bound clip. *Why:* frozen while `B` is a placeholder, the frame would be `B`'s plate, and the take bought from it would be stale the moment `B` binds. So the chain "`B` starts on `A`'s last frame" is generated in order over two runs with an approval between them, never from a plate.
  - **`CONDITIONING_CYCLE`** (binding). Over the edges "a conditioning frame of `R` is within `B`" and "`R` has an `asset` source naming `B`", a request that reaches itself is refused, with the ring named, before any frame is frozen and before any reservation: a frame within the clip it conditions (the plate before binding, the clip itself after), or `A`'s frame within `B` and `B`'s within `A`. Its input would be its own output. An id in `within` that no request of the manifest carries is not an edge.
  - What a frame shows of a bound clip is `C7`'s decode; an image the scene places is not in `within`, and a frame showing one goes stale by the comparison when it binds, as any other change of the frame does.
- **Conditioning frames** are frozen at the final rendition's size and scaled down by the adapter for a draft; the bytes sent are recorded on the attempt. The conditioning modes are those `S4` found: text only; first frame; first and last frame; one or two reference images; a reference video (Wan 3.0; the adapter presigns the blob's remote URL, since the provider fetches only `https://`); and up to sixteen reference images on the image models.
- **Placeholder plates:** for `PLACEHOLDER`, the library returns a plate blob it generates locally and deterministically from the request (a PNG at the request's aspect, with no provider call and no ledger row) together with the declared duration and size (the final rendition's size whatever the tier, `plates.declared_size`, which is also what layout reads for a bound asset: a draft and its final lay out identically; ruling of the composite's session, 2026-12-09), so the timeline is the same before and after materialization (root `I2`: actual clip durations never feed back). When the request has a `first_frame` whose frozen frame exists, that frame is the plate. The SDK may label a plate; this child supplies the status and the blob.

### C6-D11. Speech (binding where marked)

- **Adapter** (`S4` verdict 9): `POST /v1/text-to-speech/{voice}/with-timestamps`, `eleven_multilingual_v2` by default, `pcm_24000`. The request names a voice id; nothing lists voices. `request-id`, `history-item-id` and `character-cost` are recorded. Spend is in credits (measured in M3: about 0.40 credit per character on `eleven_multilingual_v2`, where `S4` paid 1.0; reservation stays at 1 per character as an upper bound). Provider timestamps are taken as `cue` only when they map one-to-one onto the text, lie inside the audio, and give lexical words positive length and strictly advancing onsets; otherwise forced alignment runs.
- **Binding:** the audio blob, the alignment blob and the inline words are written in one lock entry, and no code path writes one without the others. *Why:* re-synthesis with the same seed does not repeat timing (`S4`).
- **`SPEECH_REQUEST_DRIFT`** (binding): the driver compares the speech set `(id, request_hash)` of every build of a run with what earlier builds of that run declared, and fails with the differing ids named, before anything is spent on a changed request:
  - a request once declared by a build of the run never changes (same id, another hash);
  - once a build has reached `palladion.run`, so that its manifest lists the scene's whole speech set, every later build declares exactly that set (an added or a removed id is drift).
  - *Why it is not "the first build's set against the second's":* a script that reads a narration's length at module level stops at that line on the first build (root `I1`'s forbidden case 4), and the SDK's exit hook then writes a manifest of the requests declared so far, over every scene the script has made. Such a script needs one build per place it reads a length, and each of those manifests is partial. So before a build reaches `run`, additions are how the script proceeds, and a request an earlier, partial manifest held that the final build does not declare is reported in the run log as materialized and not used, with what it cost (a scene the script made and did not run), not refused.
  - **The loop:** build; on the unbound-speech status materialize the manifest's speech and build again; stop when a build succeeds. A build that reports a request unbound immediately after this run locked it stops the run with the ids named (the script reads another lock directory or blob store than the materializer wrote), so the loop neither spins nor spends twice. Every other failing status stops the run with nothing spent.
- **Forced alignment** is the fallback when a provider's timestamps are absent, do not map one-to-one onto the request text, or are known bad (`eleven_v3`). It runs a CTC aligner over a transcript in which a pronunciation lexicon respells spoken letter names (`x` → `ex`, `f` → `eff`, `n` → `en`, and the rest), and maps the result back to the original tokens.
- **Trust bar, registered here before any run:** on `S4`'s hand labels (`spikes/s4/data/narration/` on `spike/s4`; audio in `~/.local/share/palladion-spikes/s4-work/narr/`), lexicon-assisted alignment is locked with `trust: "cue"` only if at least 85% of the 28 letter-name words and at least 90% of the 125-word uniform sample land within 100 ms of the label. Those are the provider's own measured rates, less the sampling slack on the uniform set (85.7% and 95.2%; the unassisted aligner scored 3.6% and 88.8%). Below either bar, forced alignment is locked as `trust: "caption"` and a cue on it raises `UNTRUSTED_WORD_TIMESTAMPS`. The measured rates go to the ledger either way. *Measured in M3:* MMS_FA with the lexicon 82.1% and 92.0%; ElevenLabs' forced-alignment endpoint 42.9% and 88.0%; both below the bar, so forced alignment is locked as `caption`. The fallback the materializer runs is MMS_FA with the lexicon (higher on both sets, no paid call).

### C6-D12. Webhook relay (binding: a deployed service other sessions will rely on)

A Cloudflare Worker `palladion-relay` in the owner's account with its own R2 bucket `palladion-relay` (strongly consistent, unlike KV; kept apart from the content-addressed bucket). It is not trusted: what it records is a hint that the materializer confirms against the provider.

| Route | Auth | Behaviour |
|---|---|---|
| `PUT /v1/expect/<client_id>` | bearer | records that a callback is expected; `201` only after the R2 write resolves |
| `POST /v1/hook/<client_id>` | none (the provider calls it) | `404` and nothing stored unless the id is expected; otherwise stores `{received_at, headers, body}` with any signed `urls` removed, and answers `200` only after the R2 write resolves, so a failed write is retried by the sender |
| `GET /v1/hook/<client_id>` | bearer | `{expected, deliveries: […]}` |
| `GET /v1/content/<client_id>` | bearer | the archived result, or `404` |
| `GET /v1/health` | none | `200` |

- `client_id` matches `^pldn-[0-9a-f]{32}$`; bodies are capped; deliveries per id are capped.
- **A video attempt registers its client id before it submits**, and is refused with `RELAY_UNAVAILABLE` when registration fails. *Why:* the relay is the only recovery path OpenRouter video has (`S4`), so it is proved reachable and writable before money is spent, and an unexpected id stores nothing.
- **Result archiving** (owner's ruling, 2026-12-07). What arrives at the hook is a hint. For a completion callback on an expected id the Worker confirms it with the provider (the job's `session_id` equals the client id), fetches the finished result into the `palladion-relay` bucket under that client id, and records the confirmation and the archived object's size beside the delivery. It builds every provider URL from the job id, which it validates, and never follows a URL the callback carries. The delivery record is durable before the callback is answered; a failed archive is retried on a repeated callback and on an authenticated read. The Worker holds a dedicated low-limit OpenRouter key as the secret `OPENROUTER_RELAY_KEY`; the main key never enters Cloudflare.
- **Recovery source order:** the materializer fetches a recovered job's result from OpenRouter while it serves it and from `GET /v1/content/<client_id>` (bearer) otherwise, and hashes what it reads either way. Recovery therefore does not depend on the materializer host returning inside the provider's retention (24 hours measured by `S4`).
- **The callback bound** (measured in M3): OpenRouter calls back on failure as well as completion, and retries an undelivered webhook about every 100 s, ten deliveries over about 15 minutes, then drops it. A relay unreachable for longer than that when a job ends loses the callback, and with it recovery and the archive; the attempt is then left to a person. As built, a completion whose archive fails is answered `503` once the delivery and an owed-archive record (per client id and job id) are durable, so the sender's retries drive it, and a cron retries owed archives until the provider's retention has passed. Bearer routes also carry two measurement and clean-up aids (`refuse_until` on `PUT /v1/expect`, an object `key` and `owed` list on `GET /v1/hook`).
- The read token lives in `~/.config/claude-secrets/PALLADION_RELAY_TOKEN` and as a Worker secret.

### Diagnostic codes this child adds

`SPEECH_REQUEST_DRIFT`, `STALE_CONDITIONING`, `UNKNOWN_PENDING_RECONCILE`, `ATTEMPT_CAP_EXCEEDED`, `ATTEMPT_IN_FLIGHT`, `GO_AHEAD_REQUIRED`, `APPROVAL_HASH_MISMATCH`, `LOCK_BLOB_MISSING`, `LOCK_BLOB_MISMATCH`, `ASSET_NOT_IMPORTED`, `RELAY_UNAVAILABLE`, `LOCK_WRITE_PENDING`, `UNTRUSTED_WORD_TIMESTAMPS`, `DRAFT_ASSET_BOUND`, `CONDITIONING_UNSUPPORTED`, `CONDITIONING_CYCLE`, `MANIFEST_INVALID`, `LOCK_INVALID`, `LOCK_KIND_MISMATCH`, `PROJECT_NOT_FOUND`, `PROJECT_MISMATCH`.

`LOCK_BLOB_MISSING` and `LOCK_BLOB_MISMATCH` have a second producer, the blob stage of `C1`'s build (K9): a change to the meaning or the fix line of either goes through the composite's session to K9.

### Architectural notes and pitfalls (advisory, provisional)

- **CLI surface** as currently imagined: `plan` (statuses and what a run would spend, with no side effect), `materialize [--kind] [ids]`, `go-ahead`, `candidates` (list, and export a candidate for viewing), `approve`, `reject`, `accept`, `reconcile`, `resolve`, `ledger report`, `blob put|get|verify|push|hydrate`, `closure export|push`, `import`, `lock verify|push|prune`, `align`.
- **Values in code (advisory):** plates are 360 px on the short side; an image model's output size is a long side of 1536 at the request's aspect; Wan 3.0 480p at 16:9 is 854×480 (M3 sent draft frames at that size and got exactly that size back); accounts and the remote are configured in `$PALLADION_HOME/config.json` or the environment.
- **Dependencies:** standard-library `sqlite3`, `urllib`, `zlib`; `boto3` for the S3 remote; `numpy` and `pillow` for the comparison and frame scaling; `torch`/`torchaudio` (`MMS_FA`, as `S4` used; an environment exists at `~/.local/share/palladion-spikes/s4-tools/fa-venv`) only behind an optional extra. `ffprobe` measures delivered video at ingest. `uv` manages the environment; the L4's system Python is 3.10.
- **SQLite on macOS** ignores `synchronous=FULL` for real durability unless `PRAGMA fullfsync=1` (and `checkpoint_fullfsync`) is set.
- **R2 and newer `boto3`:** default request checksums changed in `boto3` 1.36 and R2 has rejected some of them; `request_checksum_calculation="when_required"` is the known workaround. R2's S3 API does verify a supplied SHA-256.
- **OpenRouter** (`S4`): reserve at the catalogue rate and settle from `usage.cost`; reference-video seconds are billed; signed result `urls` are bearer secrets and are never stored; download `unsigned_urls[0]` with the key at once (the stored copy lasts 24 h); an 832×480 first frame came back as 842×486, so the draft frame size that returns exactly 480p is worth one measured call. A key over its limit gets `402`/`403` before a job exists, which is a proven non-creation.
- **ElevenLabs** (`S4`): a third concurrent request gets `429 concurrent_limit_exceeded`, also a proven non-creation; times are quantized to about 11.6 ms; `normalized_alignment` is not the one to map onto the text.
- **Until the R2 keys arrive** (owner's task `t75`), a blob can still be placed in `palladion-blobs` with `wrangler r2 object put`, which is how M1's fixture audio reaches the remote.
- **Orchestration and its two ports.** The materializer drives the eight steps through a builder (`run the scene script → status, manifest`) and a frame source (`descriptor, size → render key`; `descriptor, size → PNG`), both faked in M2 and bound to `C1`'s command line in M4. Steps 4–6 happen inside the daemon's package build, between the last build and step 7.
  - **Builder, as K9 landed it (`python/palladion/runner`):** `python3 <script> --build --out <out>` in its own process. It writes `<out>/requests.json` before anything can fail (none, and a stale one removed, for a scene with nothing a project scopes) and `<out>/report.json`. Exit status: 0 built; 4 speech not bound; 1 the build or the script failed; 2 usage, or a project or lock the run cannot decide; 3 the daemon could not be reached. The port reads the manifest only on 0 and 4. A status 4 whose `report.json` carries a `diagnostic` is the exit hook's partial manifest (a `"complete"` flag on the report's `requests` object is asked of K9; until it lands this is inferred).
  - **Frame source:** `palladion keys <package> --preset NAME [--size WxH] --frames FILE` gives render keys without rendering (the fast path of `C6-D10`); `palladion render <package> --frames N --size WxH --out DIR` gives the raw frame by index, which this package encodes as the PNG it freezes. On trunk today a descriptor is `{"v": 1, "frame": <index>}` and a row has no `index` or `within`; the anchor form and the two members arrive with `C1`'s next head, and the port is built for both: it hands a descriptor over as given, renders by the row's `index` (the descriptor's own `frame` when the row has none), and refuses clearly a descriptor it can get no index for. Anything the port remembers is per built package and per index, never per descriptor text: the same text resolves differently in another build.
  - **What the SDK emits today:** speech requests only. There is no image or video node and no file-reference node yet (both `C3`'s vocabulary), so on a real scene steps 7 and 8 have nothing to do until they exist; M4 proves those steps through the real ports with a request added to a real scene's manifest.
  - **The driver never sets `Scene.lock_dir`.** It writes to `<script stem>.lock/` beside the script, which the runner checks. A scene constructed in a helper module defaults to a lock directory named after that module, and the runner refuses it when it narrates; reported to `C3`/K9.
  - **Two roots, two jobs.** `Roots.project` in `palladion.client` (the `.git` root, else the script's directory) only places the daemon's cache. The `palladion.json` root scopes the ledger key and what "outside the project" means; it is at or below the `.git` root. Anything asset-scoped takes `find_project(script).root`.
- **External TeX, who does what.** `C3`'s V6 composes the request, runs TeX and dvisvgm (every cold equation of a build as one document, one page each), puts each page's SVG into the store and calls `formats.write_tex`; a cold read with no TeX on the machine is its `UNMATERIALIZED_EXTERNAL_TEX`. A scene with a `tex/` entry has a lock directory and so belongs to a project. Pushing the SVG blobs to the remote is this package's command line's job, not V6's tool's: `lock push` sends every blob a lock names, and `lock verify` hydrates and hashes them on a machine without TeX.

### Empirical unknowns

| Unknown | Resolved by |
|---|---|
| Does lexicon-assisted alignment meet the trust bar of `C6-D11`? | M3, on `S4`'s labels. **No** (82.1% letter names, 92.0% uniform): `caption` |
| Does OpenRouter call back on failure, and how long does it retry an undelivered webhook? | M3: a request built to fail after submit, and the relay's delivery timestamps; recorded in the ledger. **Yes**; about every 100 s, ten deliveries over about 15 minutes |
| Does ElevenLabs' speech history keep the alignment? | M3, only if the key is widened (`t76`). **Yes**, with each character's duration in the end field |
| Can a second key of the same account read a job the main key created (`/videos/{id}`, its content, `/generation?id=`)? | M3, first, before the Worker's archive is built; a no goes back to the design session. **Yes** (`/generation` lags a job's completion by seconds, so it is asked again) |

## Plan of Work

Four milestones, because the formats must reach `C1` before anything else exists, the state machine deserves an audit before real money runs through it, and orchestration cannot start until `C1` is on trunk. Each merges to `main` when its checks pass (`P1-D4`).

### M1 — Formats

- **Goal:** `formats` (manifest and lockfile read, write, validate, canonical hash), the serializer, JSON Schema files for both formats, and a published fixture: `S4`'s first narration segment as a lock directory with its audio in the blob store layout and in the remote. Proves the "Formats first" bullet.
- **Exposes:** `C6-D6`, `C6-D7`, the local layout of `C6-D8`. The interface-ledger entries are sent to the composite's session with this milestone.
- **Boundary:** no ledger, no adapters.

### M2 — Core against the mock

- **Goal:** blob store with directory and S3 remotes; the ledger and state machine; go-ahead, approval, reject, accept; binding status, staleness and the comparison; placeholder plates; closure export; the CLI; the deterministic mock adapter in a recoverable and a non-recoverable variant, with fault injection at every transition. Proves the Spend, Fresh clone, Conditioning and Robustness items below, and the blob-closure half of `A4`.
- **Consumes:** M1. **Exposes:** the adapter interface and the two ports.
- **Boundary:** no real provider call, no deployed service.

### M3 — Real providers, relay, remote

- **Goal:** the relay deployed; the three adapters; speech with provider timestamps and the forced-alignment fallback measured against the bar; the S3 remote against R2; the real-call evidence and spend in the ledger document.
- **Boundary:** real calls are made where they prove a contract item, once each unless a failure needs a repeat. The checks that need R2 keys wait for `t75` and are named as waiting if it has not landed.

### M4 — Orchestration

- **Goal:** on `C1`'s trunk, the eight-step order of root `I2` for a real scene, as one command: the build loop of `C6-D11` with `SPEECH_REQUEST_DRIFT`, the two ports bound to `C1`'s command line, the materializer's own project checks, closure from a `.pldn`, one example scene narrated by speech this child synthesizes for real, and a gate job that runs the orchestration against the built engine.
- **Consumes from `C1`:** the builder and the frame source as the notes above describe them; `palladion blobs <package>`, which prints `{"store", "blobs": [{"id", "size", "role", "present", "stored"}]}` for every blob a package names; the SDK scheduling cues only from `trust: "cue"` words. A daemon job carries its roots, the blob store among them (`Roots(project, cache, blobs, output)` in `palladion.client`), which is how a build this child drives gets its blob root.
- **Exposes:** `palladion-materializer run <script>`, the command an author or `C10` uses to take a scene from script to locked assets and a closed package.
- **Boundary:** nothing in `python/palladion/`, `cpp/`, `tools/` or another child's job file is edited here; a needed change goes to its owner through the composite's session. `examples/` gains this child's scene and its line in `examples/SUPPORTED`; test data that is not committed reaches the gate's hosts through `ci/blobs/c6.json`. Real provider spend in this milestone is one or two short utterances.

## Acceptance & Verification

One command runs everything that needs no network: `cd python/palladion_materializer && uv run pytest` (M1, M2 and the mock-backed parts of M3 and M4). Real-call checks are separate, opt-in tests (`uv run pytest -m real`), each recording what it spent.

**Formats (M1)**
- A manifest and a lock directory round-trip through the library byte-identically, validate against the published schemas, and reject a float, a bad id and each unsupported conditioning combination with the code named above.
- Two branches that each lock a different asset merge in git with no conflict (a test makes the two commits and merges them).
- The fixture lock directory for `S4`'s first segment validates, its audio blob verifies, and the composite's session has the ledger entries. `C1` converting its fixture is `C1`'s act; this child supplies the fixture and the reader.

**Spend (M2; the `A5` bullet, against the mock)**
- Two operating-system processes racing for one remaining attempt leave exactly one call in the mock's log.
- A request beyond the cap is refused with no call. A final-tier request with no go-ahead, or with a go-ahead for another request hash, is refused with no call.
- A delivered asset with no approval leaves the lock directory unchanged; an approval naming another hash is refused; one naming the right hash produces the entry.
- A dropped reply ends in `UNKNOWN_PENDING_RECONCILE`, and further runs make no call for that asset.
- On the recoverable mock, with the process killed at each point after the provider accepted the call, a restart ends with the asset delivered and exactly one charge. This includes a kill before the job id is stored, and kills immediately before and immediately after the commit of `LOCKED`. A kill after `SUBMITTING` commits and before the call is sent ends in `UNKNOWN_PENDING_RECONCILE` with no call in the mock's log, and stays there across runs until `resolve`. On the non-recoverable mock, a kill after the reply is journaled loses nothing.
- A plain rerun while a candidate awaits approval makes no call and reports the candidate; `--regenerate` makes exactly one more, under the cap.
- A second checkout of the same project and scene, lacking the first one's lock entry, adopts it with no call, and the two entry files are byte-identical.
- A kill between the lock entry write and the commit of `LOCKED`, followed by a run from a different checkout, leaves that checkout's lock directory untouched and commits `LOCKED` from the first checkout's file. When the first checkout's entry has been replaced by another binding, the row stays `LOCK_WRITE_PENDING`.
- A draft entry's attempt ordinal does not count against the final tier's cap.
- With the remote failing, an attempt never passes `FETCHED` and the lock directory is unchanged; when the remote returns, a run completes it with no provider call.
- A second build with a changed speech request fails with `SPEECH_REQUEST_DRIFT` naming the asset (ports faked here; real in M4).
- Two project directories with the same `project` and `scene` share attempt counts through the one ledger, which is not inside either.

**Fresh clone (M2)**
- With an empty `$PALLADION_HOME` and a reachable remote, hydrating a committed lock directory and then materializing one new asset leaves every existing entry file byte-identical and leaves exactly one call in the mock's log.

**Blob store (M2; real remote in M3)**
- Put, get, verify, push and hydrate round-trip against the directory remote and a local S3 server. A flipped byte in a local blob fails `verify` and makes its lock entry `LOCK_BLOB_MISMATCH`; a missing blob is hydrated, or is `LOCK_BLOB_MISSING` with no remote. A path outside the project with no import entry raises `ASSET_NOT_IMPORTED`.
- **`A4`, blob-closure half (transport, M2):** `closure export` of the fixture scene, copied to the second Mac (`ssh mini`) into an empty directory, passes `shasum -a 256 -c MANIFEST.sha256` there with no Python and no project checkout. That the set is complete is proved in M4 against a real package; the render on the second machine is `C7`'s and `C9`'s.
- (M3, needs `t75`) the same round trip against `palladion-blobs`; a presigned URL fetched by `curl` from outside; and one reference-video request that the provider accepts with a presigned URL of a pushed blob.

**Conditioning and plates (M2)**
- With a fake frame source over PNG fixtures: an unrelated edit (same render keys) and a render-epoch change with identical pixels both report the asset fresh; a visibly different frame under a new render key, a changed input blob that changes the frame, a prompt edit, and a changed final resolution each report `STALE_CONDITIONING`; `accept` re-pins and the next check is fresh; a plain run on a stale asset makes no call; `accept` on a speech asset is refused; a go-ahead given at 720p does not release a 1080p final. The mock's call log is empty throughout.
- The comparison passes its must-pass fixtures and fails its must-fail fixtures.
- An unmaterialized generation request resolves to a plate that decodes as a PNG of the declared aspect, identically on two runs, with no ledger row.

**Adapters, relay and speech (M3; real calls)**
- Speech: one real utterance is locked as audio, alignment and words in one entry; the end of the last alignment character is within 5 ms of the audio's length (`S4` measured 1 ms), and every word's `t0`, `t1` lies inside the audio.
- Image: a draft and, after a go-ahead, a final are delivered, approved by hash and locked; `media` records what ingest measured.
- Video: a 480p draft conditioned on first and last frames is delivered and locked with its frozen frames; the ingest check finds 30 × duration frames.
- **Recovery through the relay:** a real video submit whose reply is discarded unread, through the production code path, ends `LOCKED` after a restart with one charge on OpenRouter's side.
- **Archive:** the same job's result read from `GET /v1/content/<client_id>` has the SHA-256 of the copy fetched from OpenRouter; and with the provider fetch failing by fault injection, a restart ends `LOCKED` from the archive.
- **No recovery path:** an image reply dropped by fault injection after the real call stays `UNKNOWN_PENDING_RECONCILE` across runs until `resolve`.
- The relay refuses an unexpected id with `404` and stores nothing; its URL and what it stores are reported to the composite's session.
- Forced alignment: the rates on `S4`'s labels against the bar of `C6-D11`, and the resulting trust level.
- The ledger document lists every real call with its cost; `ledger report` agrees with it per provider.

**Orchestration (M4)**
- **Against the built engine, with the mock speech provider (a gate job on the hosts that render):** for a copy of a real narrated scene with an empty lock directory, `palladion-materializer run <script>` ends with the lock entry written, a closed package and a run log that shows the order; the first build exits with the unbound status and the last with 0, and the mock's log holds one call per utterance.
- A script that reads a narration's length at module level, at two places, is taken to a closed package in three builds with one call per utterance.
- **Drift:** a script whose utterance changes once its speech is bound fails with `SPEECH_REQUEST_DRIFT` naming the asset, with no call for the changed request; so does one that declares another utterance after a build has reached `run`. A script that makes two narrated scenes and runs one ends with a closed package, and the run log names the other scene's utterance as materialized and not used, with its cost.
- **No progress:** a script that reads its speech from another blob store than the materializer writes to stops after one materialization with the ids named, and a rerun makes no call.
- A build that fails with any other status stops the run with nothing spent.
- **Steps 7 and 8 through the real ports:** with a video request conditioned on a frame of the built package added to the manifest in the test, the conditioning frame is rendered by the engine, frozen and pinned with its render key; an unchanged package is fresh by key alone with no render; an edit that visibly changes that frame reports `STALE_CONDITIONING`. Mock provider throughout. The pin records the descriptor and, when the row has one, the index.
- **Frames that show clips** (against a frame source that prints `index` and `within`, which the real one does from `C1`'s next head): a request whose frame is within its own clip, and two requests each within the other's, are refused with `CONDITIONING_CYCLE` naming the ring, with nothing frozen, reserved or sent; a request whose frame is within another's clip waits while that one is unbound and is frozen and sent once it is bound; rows without the two members behave as before. A second build of a run is never answered from what the first build's package resolved.
- **Real speech (opt-in, once):** this child's example scene is materialized with a real synthesized utterance, its lock entry committed, and a clip rendered from the closed package and muxed with the locked speech blob by `ffmpeg` in this test (the production mux is `C7`'s), in which the narration is audible at the cue's frame. The scene joins `examples/SUPPORTED`.
- **Project:** the materializer refuses, before any reservation, a manifest whose project is not the one `palladion.json` names for its lock directory, and a second lock directory, at another place under the project root, for a `(project, scene)` the ledger already knows. A successful build that leaves no `<out>/requests.json` is a scene with nothing to materialize.
- **`A4`, blob-closure half (completeness):** a scene names, besides its narration, a blob put into the store from an in-project file with no import entry (through `resolve_asset` and the scene's blob reference, since the SDK has no file-reference node yet). The closure exported from its `.pldn` is exactly the set `palladion blobs` lists, and used alone as the blob root (an empty store otherwise, no remote configured) it satisfies every blob reference of the package under the daemon's own check.
- The package's gate jobs run the no-network suite and the orchestration tests.

**Verification call:** one buildability review of this document by `doperpowers:adversarial-reviewer`; whole-branch `doperpowers:review-code` at `high` before the branch closes (the composite's Verification section).

## Outcomes & Retrospective

**Outcome (2026-12-09).** A scene script goes from declaration to locked assets and a closed package with one command, `palladion-materializer run <script>`. It runs the build loop of `C6-D11` against `C1`'s runner and the drift rule over every build of a run, then steps 7–8 over the last build's package. Every acceptance group of this document has its check: Formats (M1); Spend, Fresh clone, Blob store, Conditioning and plates (M2); Adapters, relay and speech (M3); Orchestration (M4). The M4 checks run against the built engine on the mini (Metal) and the L4 (Vulkan) in the gate job `materializer-engine`, and the example scene's real narration runs in `examples`. Real spend over the child: OpenRouter $0.49826, ElevenLabs 432 credits.

**What the design got right.** Formats first, with a fixture other children could build against, let `C1` integrate speech before any provider code existed. The single journaled compare-and-write path for lock entries, together with the reservation rules, absorbed every concurrency and crash case the reviews raised without a change of state machine. Because the ports were faked in M2, M4 bound them to real command lines with no change to the driver's contract.

**What execution changed.**
- The drift rule moved from "the first build's set against the second's" to a rule over a run's builds. The cause is the SDK's exit hook, whose partial manifests are how a script that reads a narration's length at module level proceeds. The executor added two stops the rule implies but does not state, both found by review:
  - a partial build that drops what stopped the previous one stops before spending again;
  - a build that exits 0 must name its own package.
- Frames that show clips (`within`, `CONDITIONING_CYCLE`) arrived during M4. Because the frame source answers a row rather than a key, the daemon's next head (anchors, `index`, `within`) needs no change here.
- The project rule's "one lock directory per `(project, scene)`" collides with `examples/`, where every scene is `scene.py` under one project. The example scene therefore carries its own `palladion.json`, and a later narrated example needs the same until the examples convention changes.

**Left open.**
- The CLI's `materialize --regenerate` and `accept` have no frame source for `render` inputs (tech-debt issue #2). Nothing meets this until `C3` emits image and video nodes.
- Logged on tech-debt issue #2, each with its reason: a run's `--out` directory is not private to the run; a scene cannot be moved inside its project, because the ledger remembers where a `(project, scene)` lives; `lock push` takes the remote's presence for a blob this checkout never fetched, without hashing it; an explicit `approve` by hash does not go through binding status.
- Built since this was first written, on trunk at `e3bc502b`: `run` ends by pushing the lock's blobs, `tex` SVGs included, and the daemon's verify-once memo of blob digests (`C6-D8`) is in `blob_stage`.
