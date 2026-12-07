# palladion_materializer (C6)

The materializer: request manifest and lockfile formats, blob store, spend ledger, provider adapters. Design and contracts: `docs/doperpowers/plans/2026-12-05-p1-c6-materializer.md` (`C6-D5`–`C6-D12` are binding; other children code against them).

- `src/palladion_materializer/formats/`, `blobstore/local.py`, `blobstore/resolve.py` and `plates.py` import only the standard library: the authoring SDK imports them at build time. Third-party imports (boto3, numpy, Pillow) go in the modules that need them, imported lazily.
- Every on-disk JSON goes through `formats.jsonio.dumps`; no floats anywhere (fractional values are decimal strings), because request identity is a hash of canonical JSON.
- The JSON Schemas in `formats/schemas/` are published contracts written by `scripts/make_schemas.py` from the Python grammars: edit the script and rerun it, never the JSON (a test checks they match). The Python validators and the schemas must accept and refuse the same documents (parity tests).
- `ledger.py` owns every attempt transition; `core.py` drives rows through it and is the only writer of lock entries (from `DELIVERED` with an approval naming the blob, or adoption from `LOCKED`, through the journaled intent; `accept` re-pins without an attempt). Adapters (`adapters/base.py`) only talk to providers: `submit` returns the raw reply, which the core journals before anything parses it.
- A row is held by one live process: its `owner` token is an `flock` on `$PALLADION_HOME/run/<token>`, so a restart tells an orphan (take it over with restart rules) from a row another worktree is driving. Never clear owners by hand.
- Fault points (`faults.point`, `PALLADION_FAULTS`) are how the spend tests kill real processes at named points; keep a point at every new transition.
- Nothing identifying an account is committed (the repository is public): S3 endpoints, relay URLs and account labels come from the environment or `$PALLADION_HOME/config.json`; remote error messages scrub the endpoint.
- Tests never write to the default `$PALLADION_HOME` (`~/.local/share/palladion`): `tests/conftest.py` points it at a tmp dir and fails the session if the real store changed. `tests/helpers.Env` runs the CLI in subprocesses with its own home, mock provider directory and remote.
- `fixtures/s4-narration/` is the speech fixture `C1` consumes; regenerate it only with `scripts/make_s4_fixture.py` (deterministic), and its blobs live in the store and the `palladion-blobs` bucket, not in git. Its alignment blob is S4's reply re-serialized, a fixture-only exception: M3 stores the reply's alignment as delivered. `fixtures/perceptual/` fixes the comparison's thresholds (`scripts/make_perceptual_fixtures.py`); `C9` shares it.

Commands: `uv run pytest` (no network; uses ffmpeg/ffprobe and a local S3 server); `uv run pytest -m real` for opt-in checks against R2 and providers (credentials in `~/.config/claude-secrets`).
