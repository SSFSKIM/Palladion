# C3 third round: does a change get cheaper?

Registered 2026-12-23, before any script of it was written. The [comparison with Manim CE](2026-12-23-p1-c3-ce-comparison-results.md) left one part of the owner's aim unmet: a change cost 149 lines of repair in Palladion against 115 in CE, though 130 of the 149 had a form that would have followed. Since then the guide teaches those forms first, and what the authors ran into was fixed.

**Two sets**
- **A, 35 scenes:** the [registered tasks](2026-12-22-p1-c3-ce-comparison-tasks.md) and changes again, without 33, which the guide now uses as an example. The SDK was fixed on what these scenes showed, so they test the guide on new authors, not the SDK on new work.
- **B, 14 scenes nobody here has worked on:** drawn from the owner's lessons by the same rule and code as tasks 22–36, with seed 20261223 and without the lessons already drawn: two for each family that has them (the one of tables is used up). Described by an author who reads the Manim code and nothing of Palladion. A scene that needs 3D or an imported picture is left out; none is swapped.

**Palladion side:** new authors who have never seen it, the public guide and docstrings only, on one frozen SDK. Each script is frozen before its change is disclosed; the same author then makes the change. **CE side:** for A the scripts and changes of the first comparison; for B the existing scripts, changed by a Manim author.

**Counting:** one new reader counts both sides of both sets by the first comparison's rule, without being told which numbers it gave. One judge checks the Palladion films against the registered facts, so that fewer repairs are not bought with wrong pictures. Looks are not judged again.

**What decides**
- *Met* if, on A and on B, Palladion's repair lines are no more than CE's in total, and in no family more than CE's by both a quarter and three lines (less than that is a reader's noise).
- For each repair line the reader says whether a public form would have followed. If many remain that had one, the guide still fails; if few had one, the SDK does.
- A wrong fact in a Palladion film is reported with its cause, whatever the lines say.

If it is not met, the causes are fixed and the next check is on scenes not used here; these are not run a third time.

## Result, 2026-12-23: not met

A change is not cheaper in Palladion than in Manim CE, and rewriting the guide did not make it so. 35 scenes of A and 14 of B; six new authors; SDK frozen at the row's a837deead; no first version was touched after its change was disclosed (hashes checked). The counts and the judge's table are kept with the scripts by C3.

| | Repair lines, P / CE | Asked lines, P / CE | Families worse in P |
|---|---|---|---|
| **A** | **125 / 95** | 322 / 384 | geometry 6 / 3, tables 13 / 8, equations 18 / 3, waves 27 / 8, networks 33 / 19 |
| **B** | **72 / 70** | 92 / 125 | 39–40: 10 / 2; 43–44: 24 / 4 |

On the same 35 scenes the first count gave 122 to 89 (another reader; CE's scripts are the same, so 89 and 95 show what a reader's noise is). All lines a change added, asked and repaired: 622 in P, 675 in CE.

**Where the lines come from**

| About so many lines | P | CE |
|---|---|---|
| Code written for one case, rewritten as a function or a loop for two | 54 | 16 |
| Room made: a page's rows and columns, sizes, things moved aside | 45 | 20 |
| Later clock times typed again | 15 | 15 |
| Typed values that follow from the data | 10 | 60 |
| The rest: re-linked, renamed, written in another form | 73 | 54 |

- **The tool made 12 of P's 197 repair lines necessary, and 18 of CE's 165.** The others had a form that would have followed. That was so in the first round too, and teaching those forms first changed nothing: an author writes the case that is asked for, and rewrites it when a second comes. The guide even adds to it: its advice "a dict of cases and one loop" turns a `copy()` into six rewritten lines (scene 1).
- **What follows by itself follows:** numbers, positions and ranges that depend on the data cost 10 lines against 60.
- **A page costs more than typed places:** something added means new rows, columns and areas for what stood there.

**Is it right after the change?** One judge held every film against the registered facts: 385 of 390 hold, 233 of 237 after the change. The four: the rope beyond the level slot keeps swinging (35); a system shrunk and brought back by its centre stands 0.16 off, because its content had changed in between and nothing public puts a thing back where it stood (27); braces the check wants gone, which the task doesn't say (23); 0.475 rounded down (37). Nothing asked for was missing in any film.

**What follows**
- *Fixed for the 49th:* bringing a thing back to its place and size; an action some seconds into its play, and later ones hung from a play, so that a stretch moves by one number; an area divided further without planning the page again.
- *The guide* says when a second case is a `copy()`, when a function, and stops asking for loops before there are two cases.
- **Lines of repair are no longer C3's measure of the owner's aim.** That measure was ours. It counts how an author writes more than what the tool can do; an agent's cost of a change is whether the changed film is right, and how many tries it took. The [twelve lessons](2026-12-23-p1-c3-twelve-lessons.md) each carry a substantial change, and their bar stays the owner's: nothing that depended on the change is repaired by hand. Beside it their ledger records the facts that hold after the change, the builds and renders it took, and what broke without a message.
