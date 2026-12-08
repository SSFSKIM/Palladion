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
- [ ] Execution document committed and merged to `main`; buildability review folded.
- [x] (2026-12-07T03:20Z) M1 — Formats on trunk; interface-ledger entries recorded; speech fixture published for `C1`. Reviewed clean at `642ae78` (commits `87fd648`, fixes `49e27ad`, `642ae78`); fixture `python/palladion_materializer/fixtures/s4-narration/riemann.lock/`, audio `sha256:ab18e2ffcfa04134dbc7d56ff095403ae2bab2b58cccbb5a8e5583c2216e3a0c` local and in `palladion-blobs`. Merge to trunk is the design session's.
- [x] (2026-12-07T05:30Z) M2 — Core against the mock: blob store, ledger, tiers and records, conditioning, plates, closure. Reviewed clean at `e59aa2d` (build `28549c9`..`d4c1f32`, four fix rounds to `e59aa2d`); `A4` transport passed on the second Mac; real-R2 round trip, fresh-clone restore and presigned fetch pass under `-m real`.
- [x] (2026-12-07T10:13Z) M3 — Real providers, relay, R2, forced alignment. Reviewed clean at `ec30b7b` (first half `d1f4824`..`d036dd1`, speech `4e4a11b`..`ee7b458`, fix rounds to `ec30b7b`); CI job `ci/jobs.d/c6.toml` green on mac and linux; C6's codes in `cpp/ir/diagnostics/c6.toml`. Real spend: OpenRouter $0.49826, ElevenLabs 370 credits.
- [x] (2026-12-07) The project rule of `C6-D6` (`formats.find_project`, `PROJECT_NOT_FOUND`, `PROJECT_MISMATCH`) on trunk at `3847863`: pull request #35, reviewed in two rounds, carried at `bfb2b48` in the landing of #37.
- [ ] M4 — Orchestration on `C1`'s trunk; the materializer's own project checks; whole-branch review at `high`. Waits for `C1`'s K9.b on trunk.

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
  - `<scene>.lock/lock.json` is a copy and the project file the truth: a lock directory naming another project, or a scene other than the script's stem, is refused (`PROJECT_MISMATCH`) by the build and by the materializer before any reservation; a lock directory with no `lock.json` is `LOCK_INVALID`. A project id is a plain segment, as in `lock.json`: the rule against a `.json` ending is for asset ids, which are paths of entry files. A rename changes the project file and every `lock.json` under it in one commit, with no attempt open.
  - A build needs the project only when the scene has something it scopes: a request, a file reference, or a lock directory. A scene with none of these needs no project file and writes no manifest. `<out>/requests.json` is always the current build's: a build that writes none removes one left by an earlier build, because the materializer spends from that file. A scene with a lock directory and no requests left writes a manifest with an empty `requests`.
  - Two rules the file cannot enforce: the id is distinctive among the repositories that share a host's ledger, and scene script stems are unique within a project. The materializer refuses a second lock directory for one `(project, scene)` by remembering each scene's lock directory relative to the project root.
- **`kind`**: `speech`, `image`, `video`. **`tier`**: `draft` or `final`, on `image` and `video` only: the tier the script wants bound now. **`renditions`**: the per-tier provider parameters (resolution on Wan 3.0, `quality` on images); omitted ones take the adapter's defaults (480p / 1080p; `low` / `high`).
- **`spec`** is what the asset depicts or says. **`conditioning`** lists inputs in order: `role` is `first_frame`, `last_frame`, `reference` or `reference_video`; `source.kind` is `render` (a frame the daemon renders; `frame` is a descriptor owned by `C1` and opaque here), `blob` (`{"kind": "blob", "blob": "sha256:…"}`) or `asset` (the bound output of another request in the scene, which orders generation as a DAG).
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
- `conditioning[i].key` is the fast key (the render key of a `render` source, the blob id of a `blob` or `asset` source). `conditioning[i].blob` is the frozen input: for an image input, a PNG of exactly the pixels sent at the final rendition's size, with its `width` and `height`; for a `reference_video`, the video blob itself, with no `width` or `height`.
- An import entry is `{"blob", "size", "media_type", "by", "at", "source_name"}`. `import` needs a configured remote and writes the entry only after the push is complete. `source_name` is machine-neutral: the path relative to the scene's directory, or `~/…` when the file is under the home directory and the scene is not, so no home directory enters a committed file. An outside file is found by that recorded form or by logical name through `resolve_import(name, lock)`.
- A reader honours an entry only if `approval.blob == blob` and the blob exists locally and matches its hash; otherwise the entry is rejected with `LOCK_BLOB_MISSING` or `LOCK_BLOB_MISMATCH` (it hydrates first when a remote is configured). The digest is checked when a blob enters the store, by `lock verify`, and by the daemon when it closes a package; a build between those checks existence and size, since a blob enters only by verified rename.

### C6-D8. Blob store (binding: the on-disk layout is read by the daemon, which runs no Python)

- **Local layout:** `<root>/sha256/<first two hex>/<64 hex>`, the file's bytes and nothing else, mode `0444`. A blob appears only by atomic rename of a fully written and flushed temporary file from `<root>/tmp/` (`F_FULLFSYNC` on macOS; file and directory `fsync` on Linux), and is never modified afterwards: the daemon maps blobs read-only (`C1`'s condition). A corrupt blob is replaced by rename, never repaired in place.
- **Root:** `--blob-root` where a tool takes one, else `$PALLADION_BLOB_ROOT`, else `$PALLADION_HOME/blobs`. The daemon uses the same rule without Python.
- **Digests and keys:** a blob reference anywhere (IR, package, lockfile) is the SHA-256 of the bytes, so the store's layout never enters a frame or render key. The daemon checks the existence and digest of every blob a package names when it closes the package, not on each read. Engine-internal keys (BLAKE3-256, `C1`) never enter this store; a render key is an opaque string here.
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
- **Binding status**, computed by one function the SDK and the CLI share, never stored: `PLACEHOLDER` (an image or video with no entry), `UNBOUND` (a speech request with no entry answering its `request_hash`), `LOCKED`, `STALE_CONDITIONING` (the entry is still bound and the build continues), or rejected (`LOCK_BLOB_*`).
- **Speech has no stale state.** A speech entry is bound only to the exact `request_hash` it was synthesized for, because its words index that text; an edited utterance is `UNBOUND` and step 2 synthesizes it under the cap. `accept` refuses speech.
- **Staleness** (root `I5`), for an image or video lock entry against the current manifest:
  1. `request_hash` differs, or the entry's tier is the wanted tier and its `rendition` differs from the effective one (a parameter change) → `STALE_CONDITIONING` at once.
  2. Otherwise, per conditioning input: the current fast key equals `conditioning[i].key` → fresh, with no rendering.
  3. Otherwise the current pixels are obtained (the daemon renders the frame; a blob is decoded) and compared with the frozen blob by the perceptual comparison of root `I5`. Visibly unchanged → fresh, and the equivalence is remembered locally so the next build takes the fast path; the lock entry is not touched. Visibly changed → `STALE_CONDITIONING`. A `reference_video` has no perceptual path: a different blob id is stale.
- **Exits, each explicit:** regenerate under the tier rules; or `accept <asset> --by`, which freezes the current conditioning frames (durable locally and remotely first), rewrites the entry's `request`, `request_hash`, `rendition` and `conditioning` to the current ones, and adds `{"by", "at", "from_request_hash"}` to the entry's `accepted` list. Accept changes neither `blob`, `approval` nor `provenance`, and creates no attempt.
- **None of this spends:** the staleness check and accept have no code path to an adapter.
- **Perceptual comparison:** tile-wise PSNR on the 8-bit display-encoded frame. Its thresholds are fixed by fixtures that this child commits: identical frames and a uniform one-code-value shift (48.13 dB) must pass; a small displaced object and a visible regional colour change must fail. As built: 32 px tiles, minimum tile PSNR 40 dB (advisory; the fixtures bind). `C9` compares frames across hosts with the same root-`I5` mechanism and should share these fixtures.
- **Conditioning frames** are frozen at the final rendition's size and scaled down by the adapter for a draft; the bytes sent are recorded on the attempt. The conditioning modes are those `S4` found: text only; first frame; first and last frame; one or two reference images; a reference video (Wan 3.0; the adapter presigns the blob's remote URL, since the provider fetches only `https://`); and up to sixteen reference images on the image models.
- **Placeholder plates:** for `PLACEHOLDER`, the library returns a plate blob it generates locally and deterministically from the request (a PNG at the request's aspect, with no provider call and no ledger row) together with the declared duration and size, so the timeline is the same before and after materialization (root `I2`: actual clip durations never feed back). When the request has a `first_frame` whose frozen frame exists, that frame is the plate. The SDK may label a plate; this child supplies the status and the blob.

### C6-D11. Speech (binding where marked)

- **Adapter** (`S4` verdict 9): `POST /v1/text-to-speech/{voice}/with-timestamps`, `eleven_multilingual_v2` by default, `pcm_24000`. The request names a voice id; nothing lists voices. `request-id`, `history-item-id` and `character-cost` are recorded. Spend is in credits (measured in M3: about 0.40 credit per character on `eleven_multilingual_v2`, where `S4` paid 1.0; reservation stays at 1 per character as an upper bound). Provider timestamps are taken as `cue` only when they map one-to-one onto the text, lie inside the audio, and give lexical words positive length and strictly advancing onsets; otherwise forced alignment runs.
- **Binding:** the audio blob, the alignment blob and the inline words are written in one lock entry, and no code path writes one without the others. *Why:* re-synthesis with the same seed does not repeat timing (`S4`).
- **`SPEECH_REQUEST_DRIFT`** (binding): the orchestrator records the set of `(id, request_hash)` of speech requests from the first build; a second build whose set differs fails with the differing ids named.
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

`SPEECH_REQUEST_DRIFT`, `STALE_CONDITIONING`, `UNKNOWN_PENDING_RECONCILE`, `ATTEMPT_CAP_EXCEEDED`, `ATTEMPT_IN_FLIGHT`, `GO_AHEAD_REQUIRED`, `APPROVAL_HASH_MISMATCH`, `LOCK_BLOB_MISSING`, `LOCK_BLOB_MISMATCH`, `ASSET_NOT_IMPORTED`, `RELAY_UNAVAILABLE`, `LOCK_WRITE_PENDING`, `UNTRUSTED_WORD_TIMESTAMPS`, `DRAFT_ASSET_BOUND`, `CONDITIONING_UNSUPPORTED`, `MANIFEST_INVALID`, `LOCK_INVALID`, `PROJECT_NOT_FOUND`, `PROJECT_MISMATCH`.

`LOCK_BLOB_MISSING` and `LOCK_BLOB_MISMATCH` have a second producer, the blob stage of `C1`'s build (K9): a change to the meaning or the fix line of either goes through the composite's session to K9.

### Architectural notes and pitfalls (advisory, provisional)

- **CLI surface** as currently imagined: `plan` (statuses and what a run would spend, with no side effect), `materialize [--kind] [ids]`, `go-ahead`, `candidates` (list, and export a candidate for viewing), `approve`, `reject`, `accept`, `reconcile`, `resolve`, `ledger report`, `blob put|get|verify|push|hydrate`, `closure export|push`, `import`, `lock verify|prune`, `align`.
- **Values in code (advisory):** plates are 360 px on the short side; an image model's output size is a long side of 1536 at the request's aspect; Wan 3.0 480p at 16:9 is 854×480 (M3 sent draft frames at that size and got exactly that size back); accounts and the remote are configured in `$PALLADION_HOME/config.json` or the environment.
- **Dependencies:** standard-library `sqlite3`, `urllib`, `zlib`; `boto3` for the S3 remote; `numpy` and `pillow` for the comparison and frame scaling; `torch`/`torchaudio` (`MMS_FA`, as `S4` used; an environment exists at `~/.local/share/palladion-spikes/s4-tools/fa-venv`) only behind an optional extra. `ffprobe` measures delivered video at ingest. `uv` manages the environment; the L4's system Python is 3.10.
- **SQLite on macOS** ignores `synchronous=FULL` for real durability unless `PRAGMA fullfsync=1` (and `checkpoint_fullfsync`) is set.
- **R2 and newer `boto3`:** default request checksums changed in `boto3` 1.36 and R2 has rejected some of them; `request_checksum_calculation="when_required"` is the known workaround. R2's S3 API does verify a supplied SHA-256.
- **OpenRouter** (`S4`): reserve at the catalogue rate and settle from `usage.cost`; reference-video seconds are billed; signed result `urls` are bearer secrets and are never stored; download `unsigned_urls[0]` with the key at once (the stored copy lasts 24 h); an 832×480 first frame came back as 842×486, so the draft frame size that returns exactly 480p is worth one measured call. A key over its limit gets `402`/`403` before a job exists, which is a proven non-creation.
- **ElevenLabs** (`S4`): a third concurrent request gets `429 concurrent_limit_exceeded`, also a proven non-creation; times are quantized to about 11.6 ms; `normalized_alignment` is not the one to map onto the text.
- **Until the R2 keys arrive** (owner's task `t75`), a blob can still be placed in `palladion-blobs` with `wrangler r2 object put`, which is how M1's fixture audio reaches the remote.
- **Orchestration as imagined before `C1` exists:** the materializer drives the eight steps through two ports, a builder (`run the scene script → manifest`) and a frame source (`descriptor, size → render key`; `descriptor, size → PNG`), both faked in M2 and bound to `C1`'s CLI and daemon in M4. Steps 4–6 happen inside the daemon's package build between the second build and step 7.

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

- **Goal:** on `C1`'s trunk, the eight-step order of root `I2` for a real scene in `examples/`, with real speech, `SPEECH_REQUEST_DRIFT` end to end, closure from a `.pldn`, and this package's CI job as its own file.
- **Consumes from `C1`:** every build first writes `<out>/requests.json` through `palladion_materializer.formats`; a build that needs an unbound speech asset stops with an exit status of its own; the SDK schedules cues only from `trust: "cue"` words and calls this library for the drift check; `palladion blobs <package>` lists a package's blob references with their roles; the frame descriptor; the daemon job that returns the render keys of given frames of a package at a preset without rendering (the fast path of `C6-D10`; `C1` is adding it, and its ledger entry is requested from the composite's session when this milestone is planned, not designed here); the daemon call that renders a conditioning frame; the package's list of blob references. A daemon job carries its roots, the blob store among them (`Roots(project, cache, blobs, output)` in `palladion.client`), which is how a build this child drives gets its blob root. Each is in the interface ledger before it is coded against.
- **Boundary:** nothing in `python/palladion/` or `cpp/` is edited here; a needed change goes to its owner through the composite's session.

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
- For an example scene on `C1`'s trunk, one command runs the eight steps in order and ends with a lock directory, a closed package and a rendered clip, muxed with the locked speech blob by `ffmpeg` in this test (the production mux is `C7`'s), in which the narration is audible at the cue's frame; a run log shows the order.
- Editing the narration text between the two builds of one run fails with `SPEECH_REQUEST_DRIFT`.
- **Project:** the materializer refuses, before any reservation, a manifest whose project is not the one `palladion.json` names for its lock directory, and a second lock directory, at another place under the project root, for a `(project, scene)` the ledger already knows. A successful build that leaves no `<out>/requests.json` is a scene with nothing to materialize.
- **`A4`, blob-closure half (completeness):** the example scene reads at least one in-project file that has no import entry. The closure exported from its `.pldn`, used alone as the blob root (an empty store otherwise, no remote configured), satisfies every blob reference of the package under the daemon's own check.
- The package's CI job runs the no-network suite.

**Verification call:** one buildability review of this document by `doperpowers:adversarial-reviewer`; whole-branch `doperpowers:review-code` at `high` before the branch closes (the composite's Verification section).

## Outcomes & Retrospective

Pending.
