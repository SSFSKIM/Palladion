# palladion_materializer (C6)

The materializer: request manifest and lockfile formats, blob store, spend ledger, provider adapters. Design and contracts: `docs/doperpowers/plans/2026-12-05-p1-c6-materializer.md` (`C6-D5`–`C6-D12` are binding; other children code against them).

- `src/palladion_materializer/formats/` and `blobstore/local.py` import only the standard library: the authoring SDK imports them at build time. Third-party imports go in the modules that need them, imported lazily.
- Every on-disk JSON goes through `formats.jsonio.dumps`; no floats anywhere (fractional values are decimal strings), because request identity is a hash of canonical JSON.
- The JSON Schemas in `formats/schemas/` are published contracts written by `scripts/make_schemas.py` from the Python grammars: edit the script and rerun it, never the JSON (a test checks they match). The Python validators and the schemas must accept and refuse the same documents (parity tests).
- Tests never write to the default `$PALLADION_HOME` (`~/.local/share/palladion`): `tests/conftest.py` points it at a tmp dir and fails the session if the real store changed.
- `fixtures/s4-narration/` is the speech fixture `C1` consumes; regenerate it only with `scripts/make_s4_fixture.py` (deterministic), and its blobs live in the store and the `palladion-blobs` bucket, not in git. Its alignment blob is S4's reply re-serialized, a fixture-only exception: M3 stores the reply's alignment as delivered.

Commands: `uv run pytest` (no network); `uv run pytest -m real` for opt-in real-call tests.
