# Kept results: a scene's own computing, done once

> **Status, 2026-12-23: a proposal, nothing built.** It adds one name to the authoring API and lets a run read what an
> earlier run computed, so it needs a decision (at the end). The figures come from a prototype outside the repository.

**Why.** An author who edits a heavy script waits for the script's own NumPy. In the four heaviest shots by fresh authors
it is 75 to 95% of the time between a save and planning (`../ledgers/2026-12-23-script-and-build-time.md`). Lamps that
cast shadows will remove the part that bakes light. The rest stays: a molecular simulation of 28 s, a surface round the
molecules of 4 s, the erosion of a landscape of 5 s, thousands of triangles of furniture. Each run computes it all again,
and most edits (a colour, a word, the camera, when something starts) change none of it. One of the four authors wrote
his own store of results on disk for this; it saves him 39 of 60 s.

**What it does.** `@P.kept` on a function of the script:

```python
@P.kept
def liquid(k, kind):
    ...                 # 28 s of molecules
    return positions    # numbers, arrays, and tuples, lists, dicts or the script's own objects of them
```

The next run with the same function and the same inputs reads the result from disk.

| Seconds, L4-type host, `scene.py --build` | today, every run | the same script again | after its author's real change |
|---|---:|---:|---:|
| forces (2 functions kept) | 33.0 | **2.5** | 29.3 (it moved the heating, which the simulation reads) |
| saddle (3) | 17.8 | **9.0** | **9.0** |
| container_port (3) | 54.8 | **9.2** | **9.1** |
| reading_room (2) | 53.6 | **17.5** | 60 (its new readers stand in the light) |

Each package is byte for byte the one that the script makes without it. These runs are without the ledger's other fixes.

## What makes it safe

**The key is the whole content of what goes in:** the function's compiled code without its lines, docstring and comments;
the value of every global name and closure variable it reads, and the same for every function of the script it reaches;
its arguments; the versions of Python, NumPy and Palladion; the processor's architecture. Arrays count by type, shape and
bytes. So an edit anywhere in that reach computes anew, and an edit outside it doesn't.

**What the key can't hold is refused by name,** and the function then runs as if it weren't marked, with a warning at its
line: one that reads the clock, the environment, a file or `random`; that sets a global; that is given or returns an
expression or a mobject. (A file's content can be read outside and passed in.)

**A function that changes what it was given isn't kept.** Its inputs are hashed again after it has run. That catches the
usual mistake: a function that draws from the script's shared random generator, whose later draws would differ on a run
that read the result. The warning names what changed, and the fix, a generator of its own.

**What it gives can't be written to,** on the first run as on the next, so both runs go on alike. It also makes chains
cheap: the digest of an array that came from a kept function is known. Without that, `container_port` spent 180 s hashing
the same shadow maps for each of 116 calls; with it, 0.4 s.

**What stays possible:** a function whose result varies though its inputs don't (threads that finish in another order)
gives its first answer until something changes. `PALLADION_KEPT=check` computes every kept result again and refuses a
difference; the gate can run the examples so.

**The store** is `kept/` under the cache root, one file for each key, written whole and then renamed, 4 GB at most, the
least recently used going first. The four shots take 15, 20, 580 and 25 MB. `--no-cache` neither reads nor writes it.
Deleting it is always safe.

## How an author finds it

Whoever writes the scenes reads what a run prints. When a script takes more than 5 s before `palladion.run`, the run
names where it went, sampled from a second thread twenty times a second:

    palladion: the script took 33.1 s before palladion.run: 28.2 in liquid (scene.py:169), 3.7 in envelope (scene.py:434).
    A function that only computes numbers can be kept between runs: @P.kept.

`report.json` has the same under `builder`. This line is worth having even if `@P.kept` isn't built.

## What I looked at instead

- **Keeping without a mark,** every slow function by itself. The checks above would mostly allow it, but a function that
  prints, or reads something the checks don't know of, would change silently. With a mark the author says it is pure.
- **A process that keeps the last run's objects.** Closed by the owner's ruling that no process that has built a scene
  builds another.
- **`functools.cache` or joblib.** The first ends with the process. The second looks at the function's own source and
  arguments, not at the globals and helpers it reads, and these scripts hold nearly everything in globals.

## What needs deciding

1. **The rule "a package never depends on an earlier build"** (`2026-12-22-edit-preview-design.md`, binding). A kept result
   is found by the content of everything it was made from, as a rendered frame is by its key. It still comes from an
   earlier run, and the last case above can show it. I recommend allowing it for functions the author marks, with
   `PALLADION_KEPT=check`.
2. **The name** `P.kept`.
3. **Whether to build it before the lamps land.** I would. Lamps take nothing from forces, whose 32 s are a simulation
   and a surface round it, and leave saddle the 5 s of its landscape. Until they land it is worth 8 to 45 s an edit on
   all four. About 250 lines in one new file, the line above, and tests.
