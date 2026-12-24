# Kept results: a scene's own computing, done once

> **Status, 2026-12-23: decided and built** (`python/palladion/results/`, for the forty-ninth). The rule "a package never
> depends on an earlier build" (`2026-12-22-edit-preview-design.md`) gives way for a function its author marks, because
> such a result is found by the whole content of what it was made from. Settled between palladion-advisor, edit-preview,
> C3 and palladion-e4.

**Why.** An author who edits a heavy script waits for the script's own NumPy. In the four heaviest shots by fresh authors
it is 75 to 95% of the time between a save and planning (`../ledgers/2026-12-23-script-and-build-time.md`). Lamps that
cast shadows will remove the part that bakes light. The rest stays: a molecular simulation of 28 s, a surface round the
molecules of 4 s, the erosion of a landscape of 5 s, thousands of triangles of furniture. Each run computes it all again,
and most edits (a colour, a word, the camera, when something starts) change none of it. One of the four authors wrote
his own store of results on disk for this; it saves him 39 of 60 s.

**What there is.**

1. **A run says where a slow script's time went,** by the script's own functions, when more than 5 s pass before the build
   (`core/watch.py`). `report.json` has the same under `builder.where`. Of a quicker script it names only the functions
   that took half a second or more, ran next to nothing of the SDK and took 5 ms or more a call, which are the ones to mark
   (`builder.numbers`): finding a kept result takes 2 to 3 ms.
2. **`@P.cached`** on a function: the next run with the same function and the same inputs reads the result from disk. The
   run says what that saved, or which input changed, or why a marked function can't be kept.

```
palladion: the script took 33.1 s before the build:
    28.2 s  liquid (scene.py:169), 20.3 at line 201
     3.7 s  envelope (scene.py:434)
    liquid and envelope seem to compute numbers only: marked @P.cached, each is computed once.
```

The name is `functools.cache`'s, which the authors, all of them models, know.

## What has to hold

**A package made from kept results is, byte for byte, the one the script makes without them.** All below serves that.

**The key is the whole content of what goes in** (`results/contents.py`):

- The function's compiled code, without lines, remarks and docstrings.
- Every global and closure variable it reads, by value, and the same for every function and class of the author's that it
  reaches, **in whatever file** and under whatever wrapper: a function under `@np.errstate` or made by
  `P.squish_rate_func` counts by what it holds. `style.WIDTH` counts as that one value, so another edit in `style.py`
  changes nothing.
- Its arguments. Arrays count by type, shape, bytes and layout in memory, because NumPy adds in that order. Dicts count
  with their order; so do sets of numbers, whose order is the same in every process; other sets without it.
- Installed packages: all by name and version, and the files of each one the function reaches by size and date, so a
  package changed in place counts. One installed for editing is the author's own code and counts by content.
- The SDK's functions by the text of the whole SDK, whose version stays while it changes daily, and the theme. Only its
  colours, rate functions and vector helpers may be used at all: the others make or read a scene.
- What a library computes by that is set in one place for all: NumPy's error and print settings, `decimal`'s context,
  `mpmath`'s precision.
- Python's version, the processor's features and count, and the `*_NUM_THREADS` variables. A BLAS on another number of
  threads adds in another order, and the last bits differ.

**What the key can't hold is refused by name.** The function then runs as if it weren't marked, and the run says why:

- From its code: the clock, the environment, `hash`, `globals`, `eval`, setting a global, a generator without a seed, and
  code that looks at code (`importlib`, `inspect`, `__subclasses__`, docstrings).
- From a value: an expression, an object of a scene, a lock.
- While it runs: any file or directory opened, any program or connection started, by Python's audit events. They come
  from whatever library does it.
- After it has run: everything it reaches is hashed again. What is another now is named: an argument or a global filled
  in place, or a generator it shares with the rest of the script. What an installed package's object has kept for
  itself meanwhile is no change. NumPy's and `random`'s shared generators, the recursion
  limit and the filters of warnings are compared too. A generator of its own, made inside from a number, is fine.
- From what it gives: an object of a scene, a generator, a set of numbers that would come back in another order, or an
  object that it was given and that is equal only to itself, since a copy would not be found by it.

**Both runs go on alike.** What the function gives is taken from its written form on the first run as on the next, so
arrays are read-only copies on both, laid out in memory as they were. No later write reaches what is stored. What it
prints and warns of is stored and said again.

**What differs from the unmarked script,** on every run alike: writing into an array it gave is an error, whose text names
the mark; and where it hands back an argument or a global itself, a later write to that one doesn't show in the result.

**What it can't see:** the clock or the environment read inside a package, whether a file is there (`Path.exists`), a
generator seeded with `None`, what C code opens or prints, what a pool of threads does that was at work before, and a
result that varies though no input does (threads that finish in another order). Such a function
gives its first answer until an input changes. `PALLADION_CACHED=check` computes every result found again and compares it with the stored one **by its
bytes** (arrays) and by value (all else, floats to the last bit); a difference ends the run with `ResultDiffers`.

## The store

`results/` under the cache root, one file a key, named after the function. A file is written whole beside its place and
renamed, so two shots of a film that compute one key at once leave one of two equal files. 4 GB at most
(`$PALLADION_RESULTS_GB`), the least recently used going first. `--no-cache` neither reads nor writes it, and deleting it
is always safe. Each file has the digests of all inputs by name, from which a run says what changed.

A mark that costs more than it saves, on a function called ten thousand times, is given up within the run once it has
cost a second, and the run says so.

A chain of kept functions is cheap: an array that came from one carries its digest. Without that, `container_port` spent
180 s hashing the same shadow maps for each of 116 calls; with it, 0.4 s.

## What I looked at instead

- **Keeping without a mark,** every slow function by itself. The checks would mostly allow it, but what they can't see
  would change silently. With a mark the author says the function only computes.
- **A process that keeps the last run's objects.** Closed by the owner's ruling that no process that has built a scene
  builds another.
- **`functools.cache` or joblib.** The first ends with the process. The second looks at the function's own source and
  arguments, not at the globals and helpers it reads, and these scripts hold nearly everything in globals.
- **Following attributes of the author's objects** as of his modules (`cfg.width` as one value). An object counts whole:
  an edit of another attribute computes again, which is slow once and never wrong.
