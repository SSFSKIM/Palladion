# tests/reference/portability — one render, however it is cut, interrupted or resumed

The first full-length video renders some 28,800 frames through one daemon that every session on
the machine shares. `portability.py` looks for what would be met there: a state one frame or
project leaves for the next, a crash halfway, a build that never returns, a cache file the
machine lost. Raw frames at 640x360 are compared bit for bit with an uncached render on the same
host. Its docstring states the four parts, `order`, `kill`, `hang` and `damage`, and its flags.

    tools/on <gpu host> 'python3 tests/reference/portability/portability.py order kill damage --out DIR'
    tools/on palladion-cpu 'python3 tests/reference/portability/portability.py hang damage --no-render --out DIR'

It needs `palladion` and `palladiond` of the release build and the narration blob of
`ci/blobs/k9.json`, and starts daemons of its own only. The gate jobs are `portability-order` and
`portability` (`ci/jobs.d/c9.toml`), in no group: run them at landings that touch the daemon, a
client, a cache or what the renderer keeps between frames.

| Scene | Why |
|---|---|
| `examples/foundation_seams` | 2D, 3D, a narration blob, 1696 frames |
| `scenes/rig.py` | joints stepped frame by frame at build, and a spring |
| `scenes/hold.py` | most frames are one of two pictures, reused |

`hook/sitecustomize.py` signals the daemon when a chosen job starts, with the scene script run
unmodified. To see a build that never returns by hand:

    PLD_HOOK=build:SIGSTOP:99:0 PYTHONPATH=tests/reference/portability/hook:$PYTHONPATH \
      PALLADION_RUNTIME_DIR=$(mktemp -d /tmp/pld.XXXX) python3 tests/reference/portability/scenes/hold.py --out DIR

A flipped bit in the typeset cache is reported and does not fail: its entries have no digest, by
decision (tech-debt issue #2). Lavapipe cannot stand in for a GPU (no 4-sample targets).
