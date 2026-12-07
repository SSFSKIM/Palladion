# Phase 1 Interface Ledger

> **Parent:** `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, rule `P1-D4`. Opened 2026-12-07 when Wave 1 (`C1`, with `C6` beside it) dispatched.

This ledger coordinates; what is on trunk is the contract. It records every shared record, file format, diagnostic code and diagnostic buffer with its owner and consumers, and the shared files with the order they land in. Its one writer is the session holding the Phase 1 composite, which is also the schema owner. A child proposes an entry, or a change to one, in its own ledger or report. The writer records it here, and lands shared IR additions on trunk itself; children rebase onto them.

## Rules

- **Schema:** FlatBuffers explicit field ids are contiguous from zero, so no child reserves an id range. A shared IR addition reaches trunk only through the schema owner.
- **Entries:** a name enters with its owner, its consumers, the milestone it lands in and its status: `proposed`, `on trunk <commit>`, or `changed <commit>` with a line on what moved.
- **Before a consumer codes against an entry** that is only `proposed`, its owner confirms the shape here. A consumer that needs a change asks the owner through this ledger's writer and does not fork the shape.

## Entries

| Name | Kind | Owner | Consumers | Lands in | Status |
|---|---|---|---|---|---|
| `ScenePackage` schema, `.pldn` wire form, canonical hash | IR record, file format | schema owner; first implementation `C1` G2 | every child; `P5` | `C1` G2 | proposed |
| Diagnostic codes (`RUNTIME_INPUT_IN_BAKED_SINK`, `GRID_INFEASIBLE`, `AMBIGUOUS_PREDECESSOR`, `PROPERTY_CONFLICT`, and those added later) | diagnostic codes | `C1` G2 (registry); each child adds its own here | `C8` (consumers), `C3` | `C1` G2 | proposed |
| `EvaluatedScene`, `FrameSnapshot`, frame key, render key, render epoch (`X4`) | records | `C1` G6 | `C2`, `C4`, `C5`, `C7` (chunk keys), `C11` | `C1` G6 | proposed |
| Entity-id buffer (`X4`) | diagnostic buffer | `C1` G4 | `C2`, `C5`, `C8`, `C9` | `C1` G4 | proposed |
| RHI interface (`cpp/rhi/`), with pass-level declarations, non-blocking submission and the per-capability pass mechanism (root `I6`) | C++ interface | `C1` G3 | `C2`, `C4`, `C5`, `C7`, `C11` | `C1` G3 | proposed; starting point `spikes/s3/rhi/rhi.h` on `spike/s3` |
| Render preset field fixing each pass implementation and the expression evaluator | record | `C1` G3, G4 | `C4`, `C5`, `C9`, `C11` | `C1` G3 | proposed |
| Encoder hand-off (who holds a surface or buffer when) | C++ interface | `C1` G4 | `C7` | `C1` G4 | proposed |
| Request manifest `palladion.requests/1`: written by the builder per build, not committed; requests with stable ids, kind, tier, spec, conditioning sources (`render` frame descriptor owned by `C1` and opaque to `C6`, `blob`, `asset`); no JSON floats; `request_hash` computed only by `C6`'s library. Shape: `C6-D6` | file format | `C6` | `C1` (fixture; supplies the frame descriptor), `C3`, `C10` | `C6` M1 | proposed |
| Lockfile `palladion.lock/1`: the directory `<scene>.lock/` beside `<scene>.py`, `lock.json` plus one JSON file per asset under `assets/` and per import under `imports/`, so parallel worktrees merge without conflict; an entry is honoured only if its approval names its blob and the blob exists and matches; delivered bytes are never rewritten, and what the files do not say about themselves (BT.601 limited range, alpha 254 as opaque) is in `media` for decoders; each entry records the `rendition` it is pinned to (per-tier parameters such as resolution or output format), and a changed rendition at the same tier is a parameter change (`STALE_CONDITIONING`); a conditioning pin's blob is a PNG with its size for image inputs and the video itself for `reference_video`; a speech request with no entry for its exact request hash is `UNBOUND` (speech has no stale state and cannot be accepted across a text change). Shape: `C6-D7`, `C6-D10` | file format | `C6` | `C1` (speech fixture converts to it), `C2` and `C7` (decode per `media`), `C3`, `C9` (`A4`), `C10` | `C6` M1 | proposed |
| Speech asset: a lockfile entry of kind `speech` whose blob is a 24 kHz mono WAV and whose `speech.words` give each token's code-point range in the spoken text and its first-to-last-letter span in integer Flicks from the first sample; a cue fires at the `t0` of the word containing its character offset; only `trust: cue` may schedule visual events (`UNTRUSTED_WORD_TIMESTAMPS`); approved by `policy:speech-auto`. `C6` ships `S4`'s first narration segment as `C1`'s fixture with M1. Shape: `C6-D7`, `C6-D11` | record in the lockfile | `C6` | `C1` (fixture), `C3` (cue scheduling), `C7` (mux, captions) | `C6` M1 | proposed |
| Blob store: local layout `<root>/sha256/<2 hex>/<64 hex>`, mode 0444, created only by atomic rename from `<root>/tmp/`, never modified; root from `--blob-root`, else `$PALLADION_BLOB_ROOT`, else `$PALLADION_HOME/blobs` (`PALLADION_HOME` defaults to `${XDG_DATA_HOME:-$HOME/.local/share}/palladion`); references `sha256:<64 hex>` in JSON and the same 32 bytes in the IR; remote keys `sha256/<64 hex>` in `palladion-blobs`; closure export = the layout plus `MANIFEST.sha256` for `shasum -a 256 -c`; Python API put, get, verify, push, hydrate, presign, `resolve_asset`. The daemon reads the layout directly and checks a package's blobs when it closes the package. Shape: `C6-D8` | layout and library interface | `C6` | `C1` (daemon), `C2` (SVG, images), `C5` (glTF), `C7` (media in), `C9` (`A4`) | `C6` M1 (local), M3 (remote) | proposed |
| Spend ledger: `$PALLADION_HOME/ledger.sqlite3` (WAL) with a journal in `$PALLADION_HOME/journal/`, per provider account and UTC calendar month; states and reservation rule `C6-D9` | file format | `C6` | `C9` (`A5`) | `C6` M2 | proposed |
| Webhook relay `palladion-relay`: a Cloudflare Worker storing callbacks in its own R2 bucket `palladion-relay`, keyed by client identifier; routes `PUT /v1/expect/<id>`, `POST /v1/hook/<id>`, `GET /v1/hook/<id>`, `GET /v1/health`; read token `PALLADION_RELAY_TOKEN`. Shape: `C6-D12` | service | `C6` deploys it (authorised by this composite's session) | `C6` | `C6` M3 | proposed; URL recorded at deployment |
| Diagnostic codes added by `C6`: `SPEECH_REQUEST_DRIFT`, `STALE_CONDITIONING`, `UNKNOWN_PENDING_RECONCILE`, `ATTEMPT_CAP_EXCEEDED`, `ATTEMPT_IN_FLIGHT`, `GO_AHEAD_REQUIRED`, `APPROVAL_HASH_MISMATCH`, `LOCK_BLOB_MISSING`, `LOCK_BLOB_MISMATCH`, `ASSET_NOT_IMPORTED`, `RELAY_UNAVAILABLE`, `UNTRUSTED_WORD_TIMESTAMPS`, `DRAFT_ASSET_BOUND`, `CONDITIONING_UNSUPPORTED`, `MANIFEST_INVALID`, `LOCK_INVALID`, `LOCK_WRITE_PENDING` | diagnostic codes | `C6` (entered into `C1`'s registry) | `C8`, `C3`, `C10` | `C6` M1–M4 | proposed |
| `palladion_materializer.formats` and the local half of `.blobstore`: standard-library-only modules the SDK imports at build time | Python modules | `C6` | `C1` (SDK) | `C6` M1 | proposed |
| Render-key query: a daemon job returning the render keys of given frames of a package at a preset, without rendering (root `I5`'s staleness fast path) | daemon job | `C1` | `C6` M4 | `C1` | proposed; shape follows with `C1`'s document |
| Tile-PSNR perceptual comparator with must-pass and must-fail fixtures (root `I5`'s perceptual comparison) | Python library and fixtures | `C6` | `C9` (cross-host comparison of `A4` shares it) | `C6` M2 | proposed |

## Shared files and landing order

| File or directory | Owner | Order |
|---|---|---|
| `cpp/ir/` schema files | schema owner | lands through the schema owner only |
| Top-level build (`CMakeLists.txt`, toolchain files), CI configuration, `.gitignore` | `C1` G1 | `C1` lands the build and CI skeleton first. Until then `C6` keeps everything under `python/palladion_materializer/` (code, tests, its own `pyproject.toml`) and runs its tests locally; afterwards it adds its CI job as its own file |
| `python/palladion/` | `C1` | — |
| `python/palladion_materializer/` | `C6` | — |
| `examples/` | `C1` opens it with the `G4` fixture | each child adds scenes to the supported list as they land |
