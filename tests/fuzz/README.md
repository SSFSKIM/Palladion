# tests/fuzz — bad input never takes the daemon down (C9 `M1`)

Coverage-guided fuzz targets under AddressSanitizer and UndefinedBehaviorSanitizer. A diagnostic
is always a right answer. A crash, a sanitizer's report, 60 s on one input (the daemon's own limit
for a typesetting call) or more than 2 GB of memory is a defect, whatever the input was. (These builds are
several times slower than the shipped one: roots nested to the depth limit take 11 s here, more on a busy
machine, and curves that use up their sampling budget 13 s.)

| Target | Input | Reaches |
|---|---|---|
| `package` | a wire package, changed field by field through the schema so that it still verifies | every stage of the build job, `ExprIR` included, and the evaluation of three frames |
| `typeset` | one byte of kind, then LaTeX, text or a layout tree | `palladion_typeset` through its C interface; a panic the library caught fails too, since its message helps no author |
| `pldn` | raw bytes | `parse_container`, the canonical hash, the dump |
| `ipc` | raw bytes | framing and `verify_message` |

**In every sanitizer build** (`unit-sanitize`, so premerge) each target replays `regressions/<target>/`:
a few ordinary inputs and the reproduction of every defect fixed. A reproduction goes in with its fix, made
small with the target's own `-minimize_crash=1`, and named for what was wrong.

**The search** needs Linux (Apple's toolchain has no libFuzzer) and a release build for its seeds, the wire
packages of `examples/`:

    tools/on palladion-cpu 'python3 tests/fuzz/seeds/make_seeds.py --out ~/c9/seeds'
    tools/on palladion-cpu 'tests/fuzz/run_fuzz.sh --build'
    tools/on palladion-cpu 'tests/fuzz/run_fuzz.sh ~/c9/fuzz 600 9 package'

Copy the seeds into `~/c9/fuzz/<target>/corpus` first; the corpus grows there from run to run. The gate
job `c9-fuzz` does all of it for ten minutes. Run one input with `build/fuzz/tests/fuzz/pld_fuzz_<target> FILE`;
`PLD_FUZZ_SHOW=1` makes the package target say what became of it, which over a whole corpus shows how many
inputs still reach the evaluator and which refusals stop the rest. Scenes that name files need them in the
blob store (`$PALLADION_BLOB_ROOT`); without, they are refused before their frames are evaluated.

A new parser of outside files gets a target here when it lands: a `src/<name>_fuzz.cpp`, a line in
`CMakeLists.txt`, its seeds.
