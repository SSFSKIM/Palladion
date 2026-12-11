# C12.N1 — Frame Values: execution report

The report of `docs/doperpowers/plans/2026-12-11-p1-c12-n1-frame-values.md`, one section per milestone, written by the milestone's executor. Hosts are aliases; nothing here was timed.

## M1 — The description's form, its hashes, the snapshot bridge

Grounded on `origin/main` at `d64f3a718` (the branch at `161e7554b`, docs only above it). `K5.d` and the step clip are not on trunk; `M1` does not depend on them.

### What was built

- `cpp/scene/` in the build: the line `cpp/scene  # N1 (C12)` in `PALLADION_DIRECTORIES` of the top-level `CMakeLists.txt`, after `cpp/ir cpp/eval` (`D13`). The evaluator's private header is reached by an include directory added PRIVATE to `N1`'s own targets only (`pld_scene_private_eval` in `cpp/scene/CMakeLists.txt`); no `M1` file includes it, and `pld_scene` links only `pld_ir` until `M2` needs `pld_eval`.
- `pld_scene` (namespace `palladion::scene`):
  - `description.h`: the records of the Contracts section, field for field (`Path32`, `GeometryRef`, `Draw2`, `Draw3` with `Kernel` and `Material`, `CardContent` and `Card`, `View` with `CameraStep`, `Scene3` with `Light`, `OverlayStep`, `FrameDescription`), each record and section with its hash, entity ids beside the records; `sections()` (every section's kind and hash, in order) and `sections_digest()`; `DescriptionBuilder` for descriptions written by hand (it computes every hash from the values, and stores what it is given without collapsing); `validate_description`.
  - `hashes.h`: one function per row of the hash table (`path32_hash`, `draw2_leaf`, `draw3_leaf`, `card_content_hash`, `card_leaf`, `view_hash`, `scene3_hash`, `overlay_step_hash`, `sections_digest`), BLAKE3-256 with the domain strings as written, each able to hand back its preimage for the golden test.
  - `bridge.h`: `describe_snapshot` (snapshot bytes to a description, every draw a record the description holds, an inline path a generated `Path32`, a path resource by its hash; no package, no evaluator) and `to_snapshot` (packed as the evaluator packs: the object tree, defaults forced).
- `pld_scene_key_contract`: the key's contract as a library of cases taking the key as `std::function<Hash(const FrameDescription&)>`; `register_key_contract(suite, key)` registers each case as a GoogleTest test of the consumer's suite. Five cases now (the field walk; paint order; section boundaries, across steps and between a card's content and the overlay; geometry by content and kind; grouping and pins never in the key). `M2`'s package-based cases join the same list (`key_contract_cases()`), and `N3` links the library with its graph's hash exactly as `pld_scene_key_contract_test` links it with `sections_digest`.
- Tests: `pld_scene_test` (hashes and goldens, the bridge, validation) and `pld_scene_key_contract_test`.

### Proofs

| Proof | Command | Result |
|---|---|---|
| Reference fixtures: every fixture of `pld_closedform_s3` and `pld_closedform_k6` goes snapshot to description to snapshot with the same bytes, and the description validates at the preset's shutter steps | `ctest --preset release -R pld_scene` on `palladion-cpu` (`SceneBridge.EveryClosedFormFixtureRoundTripsByteForByteAndValidates`) | passed; both registries present (the test fails if either links none) |
| How the fixtures were reached | the test links the two OBJECT libraries (`pld_closedform_s3` from `tests/reference/`, `pld_closedform_k6` from `cpp/render/frame/`) as a renderer's runner does, and iterates `closedform::fixtures()`; nothing under `tests/reference/` is edited | — |
| The bridge is faithful field by field: the rich snapshot and each of its variants with one stored bit flipped, at every stored byte the binary schema reaches, round-trip byte for byte | `SceneBridge.EveryStoredByteOfEveryFieldRoundTrips` | passed |
| Keys (part): over a snapshot holding every field and every union member, every stored byte of every non-`non_semantic` field changes the digest, an entity id's never does; the test walks the reflection schema and fails for any field reachable from `FrameSnapshot` the snapshot does not hold, so a field added to `snapshot.fbs` fails it until the record holds it | `pld_scene_key_contract_test` (`SectionsDigest.EverySemanticSnapshotFieldChangesTheKeyAndEntityIdsDoNot`) | passed; over 1,000 semantic bytes and 36 entity-id bytes (nine ids). A mutation run with `opacity` dropped from the `Draw2` leaf failed it, naming each opacity byte |
| Golden bytes: one record of each kind (`Path32`; `Draw2` by resource and generated; `Draw3` mesh and kernel; card content; card; view; 3D; overlay step; sections), each preimage compared with a longhand restatement of the table written in the test and with the committed preimage, and its hash with the committed hash | `SceneHashes.*` with `cpp/scene/tests/data/golden_leaves.txt` | passed |
| Validation: the one-encoding rules as `validate_snapshot` states them, and stale or misnamed hashes | `SceneValidate.*` | passed |
| Sanitize build | `ctest --test-dir build/sanitize -R pld_scene` on `palladion-cpu` | both tests passed (address and undefined-behaviour sanitizers, which abort on a finding); the description outliving its freed buffer is among them |
| Full release suite | `cmake --build --preset release`, then `ctest --preset release -LE gpu` on `palladion-cpu` (the gate excludes `gpu` on `linux` the same way) | build clean, no warning from `cpp/scene/`; 61 of 61 passed. Run without `-LE gpu`, the two GPU tests `pld_render_tier0_gpu_test` and `pld_render_delegate_gpu_test` fail there for want of a Vulkan driver ("Found no drivers"), on a host with no GPU; nothing of `M1` reaches them |

### Decisions the plan did not settle

- **`validate_description` restates no rule.** It checks what only a description has (every stored hash is its values' hash; a generated geometry is named by its `Path32`'s hash; a resource holds no path), then runs `validate_snapshot(to_snapshot(d), n, Full)`, so its one-encoding rules and messages are the snapshot's by construction and follow trunk with no mirror to keep. The cost is one pack per call; the self-check of `D4` packs anyway.
- **The bridge is faithful, not judging.** `describe_snapshot` carries every value as stored (an enum outside its list, a per-step vector of equal entries) and leaves judgment to `validate_description`; it refuses only a buffer that is not a `FrameSnapshot`, a required value a record has no absence for, and a union member a record does not know. That is what lets the field walk flip any bit and still get a description to key.
- **Physical shape** (the plan leaves it to the executor): an overlay step holds `const Draw2*` into record blocks it holds by `shared_ptr`, so `M2` can point a frame at resident blocks without copying records; a card's content is a shared `CardContent`; the description holds its sections and a `pins` list (`D7`'s pin). The paint kind is `Paint2D`'s union tag less one and `GeometryRef`'s kind is `Geometry2D`'s tag less one, as the table numbers them.
- **The key-contract library carries the rich snapshot and the schema walk**, so `N3` runs the field walk with its own key, and `N1`'s bridge test reuses them.
- **`CLAUDE.md`'s layout line**: not edited on this branch (settled by the plan's author after `136a8aa90`).

### For the plan's author (contract reading)

- Settled by the plan's author as built (the Contracts row now says so). Plan line 131 (`Draw3`'s leaf): "u8 kind, then the mesh's hash, or the kernel's hash, vec(u32 output), …, f32×4 domain; vec(f32×16 model), …" is built as: a mesh contributes its hash alone; a kernel its hash and then `outputs`, `leaf_count`, `params`, `u_samples`, `v_samples`, `domain`; then the common fields. The other reading (every draw hashing empty kernel fields after a mesh's hash) is equally injective; this one is recommended because the kind byte already separates the two and a mesh then has no fields it cannot hold. The goldens fix it; a ruling the other way changes `draw3-mesh` only.
- No field of `snapshot.fbs` lacks a record field, and no ordering was left open: the hash orders are the table's (`leaf_count` precedes `params` in the record though its schema id is 6).

### Not verified

- The macOS build of `cpp/scene/`'s targets: the MacBook's load was about 90 when it would have run, so it was not built there; the gate's `unit` on `mac` builds and runs these tests.
- Nothing on `mini` or `palladion-l4`; no gate job.

### After review (`doperpowers:review-code`, high)

- Finding fixed: `describe_snapshot` read `Tier1Draw.translucent` and `double_sided` through FlatBuffers' accessors, which take any non-zero byte as true, so a stored 2 came back as 1 and `validate_description` passed a frame `validate_snapshot` refuses. The bridge now reads the stored byte and refuses one above 1 with `SNAPSHOT_INVALID`, naming the field (`tier1.draws[0].translucent: stored as 2; a bool is stored as 0 or 1`). These are the snapshot's only bool fields. Test: `SceneBridge.RefusesABoolStoredAsAnythingBut0Or1` sets each of the four bool bytes of the rich snapshot to 2 and checks that `validate_snapshot` and the bridge both refuse it.
- Re-run on `palladion-cpu`: `ctest --preset release -R pld_scene` and `ctest --test-dir build/sanitize -R pld_scene`, 2 of 2 passed in each, build without warnings.
