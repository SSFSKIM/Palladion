# What this package ports from Manim

Modules here are written from Manim Community Edition 0.20.1 (MIT). Its two licence
texts are beside this file: `MANIM-LICENSE.txt` (3Blue1Brown LLC) and
`MANIM-LICENSE.community.txt` (the Manim Community developers).

| Here | Written from (Manim CE 0.20.1) | What changed |
|---|---|---|
| `scene.py` (`Scene.add`, `remove`, `replace`, `bring_to_back`, the foreground list) | `manim/scene/scene.py` | Its module docstring |
| `composition.py` (`AnimationGroup`, `LaggedStart`, `Succession`) | `manim/animation/composition.py` | Its module docstring |
| `scenelist.py` (the scene-list model) | `manim/scene/scene.py` (`add`, `remove`, `replace`, `restructure_mobjects`, `get_restructured_mobject_list`, `add_mobjects_from_animations`, the foreground list, `play` as the Cairo renderer runs it), `manim/animation/animation.py`, `composition.py` (with the groups' `interpolate`, whose clocks decide a `Succession`'s set-ups), `fading.py`, `transform.py`, `indication.py`, `transform_matching_parts.py`, `creation.py` (`ShowSubmobjectsOneByOne`, `Write`), `speedmodifier.py` (`ChangeSpeed`) (each class's set-up, begin, finish and clean-up), `manim/utils/iterables.py` (`list_update`, `remove_list_redundancies`) | Over handles, whose members it reads and never changes; kept to what changes the two lists; no alignment of families (`Transform.begin`'s padding) and no inversion of a reversed `Write`'s member lists, each stopped where it would show (its docstring) |
| `animation.py` (`Animation.set_default`) | `manim/animation/animation.py` | — |

The scene-list model is compared with the pinned release after every play of the
timelines in `tests/scenelist_gen/scenelist.json` (`tests/test_scenelist.py`), and of
the guard table's ports in `tests/scenelist_gen/ported.json` (`tests/test_owners.py`).
