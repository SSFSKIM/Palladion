# Map of crossings between phases

> **Parent:** the root spec, `docs/doperpowers/specs/2026-12-05-palladion-design.md`, section "Crossings between phases" under Cross-Child Contracts. **Steward:** the writer of the root spec and of the cross-phase contracts (by role, not by session).

This is an index, not a spec: it binds nothing itself. Each crossing points at the documents that bind it today, or says that none does yet and names the producer and consumer that will extend it together, with a moving picture and an edit. A crossing changes by the route a schema change takes: the producer proposes, the steward rules, and the change lands with its first consumer; this file is updated in the same commit. Specific consumers are gated, not phases.

| Crossing | Binds it today | Extended first by |
|---|---|---|
| **Attributed, time-sampled data** with stable authored identity across meshes, curves, points, volumes and instances | Stable node ids with `file:line` provenance (root, `I1` and `I5`'s builder); meshes, paths and baked tracks in the package schema (`cpp/ir/schema/package.fbs`, `resources.fbs`) under its version step; `I2`'s reserved slots (`SubdivMesh`, `VolumeField`, `PointSplatCloud`) for the rest, which nothing binds yet | `PC`'s first rig with `P2`'s first deforming, shaded, instanced asset |
| **Bake keys and reads:** what a bake is keyed by and how a closed package reads it | `I2`'s materialization order (steps 6 and 6b) and sink rules; `I3`'s `StatefulDomain` and its rule on reads of other frames; the chained node hash of `P2`'s baked recurrences (`X3`, `X4`); the package schema's step tables (`StepClip`) for Python stepped bakes | `P2`'s recurrence job with `P3`'s first changing field, rendered through Tier 1 |
| **Invalidation:** which authored change invalidates which product | `I3`'s frame key (an edit changes the keys of only the frames whose picture can change) and `X4`; product keys in the below-package design (4.4, 4.12); `I5`'s conditioning staleness for paid assets. For bakes and rig dynamics nothing binds yet beyond the bake's key | `PC`'s clothed, haired hero, whose dynamics re-run when what they depend on changes, with `P3`'s cloth and hair solvers and `P2`'s curve rendering |

Names inside one phase are that phase's interface ledger's (Phase 1: `docs/doperpowers/plans/phase1-interface-ledger.md`), not this map's.

**Open, to the owner when it comes up:** whether the blob store's remote may be public, which decides what licensed libraries can be mirrored. The scope of the inside-pixel overlay correlation is already pending in the root (`I4`).
