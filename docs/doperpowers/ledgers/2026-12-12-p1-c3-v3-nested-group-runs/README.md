# A nested group's explicit `group=` inside an `AnimationGroup` (C3 V3, 2026-12-12)

Pinned Manim CE 0.20.1 at 10 fps, `nested_succession.py` → `nested_succession.out`, `nested_group.py` →
`nested_group.out`. Each scene is `Wait(0.5)`, the group, `Wait(0.5)`, so the group plays frames 5 to 15.
An updater counts only calls on the object itself: a leaf's `update_mobjects` also runs the updaters of its
`starting_mobject`, a copy that carries them.

- **`AnimationGroup(Succession(Wait(1), group=d))`.** The outer group suspends `d` over 5 to 15 (zero steps
  at 5 and 15). The `Succession`'s own `suspend_mobject_updating` changes nothing (`Succession.begin`
  suspends nothing); with the outer group's off, `d` runs.
- **`AnimationGroup(AnimationGroup(MoveAlongPath(x, path), group=y))`.** `y` is suspended over 5 to 15 while
  either group suspends (the outer group's group is `Group(y)`, the inner group's `mobject`), and runs with
  both off. `x` runs throughout unless the leaf itself suspends (`MoveAlongPath` defaults to not).
- **An introducing member** (`introducing.py` → `introducing.out`, the group's play on 5 to 15, or 5 to 20 for
  `Blink`'s 1.5 s). `AnimationGroup.__init__` gathers a member's `mobject` only if it does not introduce, so
  `Blink(x, group=d, introducer=True)` and `ChangeSpeed(Succession(Wait(1), group=d), {0: 1}, introducer=True)`
  leave `d` running, where without `introducer` it is suspended over the play. The same holds for an
  introducing leaf that does not suspend itself (`FadeIn(d, suspend_mobject_updating=False)`) and a nested
  introducing group with suspension off (`AnimationGroup(MoveAlongPath(d, path), introducer=True,
  suspend_mobject_updating=False)`): `d` runs in the release, where their non-introducing twins
  (`Rotate(d, suspend_mobject_updating=False)`, the nested group without `introducer`) suspend it over 5 to 15.
- **ChangeSpeed** (`changespeed.py` → `changespeed.out`, the play on 5 to 15). It rebuilds a held group as
  `type(anim)(*members, group=, run_time=, rate_func=, lag_ratio=)`, so the group it plays takes the default
  `suspend_mobject_updating`: `ChangeSpeed(AnimationGroup(Wait(1), group=d, suspend_mobject_updating=False), {0: 1})`
  suspends `d`, as the play and inside an `AnimationGroup` with `introducer=True`. A held leaf keeps its own flag. A
  held `Succession` suspends nothing itself either way; inside an `AnimationGroup` its group is the outer group's
  unless the ChangeSpeed introduces.
- **What else the rebuild drops** (`changespeed_dropped.py`, `changespeed_manim_groups.py`). A held group's
  `remover=True` is dropped: `ChangeSpeed(AnimationGroup(Rotate(x), remover=True), {0: 1})` leaves `x` drawn after
  the play, where the group alone takes it off at its end. A held `Succession`'s `introducer=True` is dropped
  without a frame changing here (the scene adds the ChangeSpeed's object at the play's start). The rebuild cannot
  call the library's own groups that take a mobject first (`Blink`, `Circumscribe`, `Broadcast`): each raises.

The SDK's tests: `python/palladion/timeline/tests/test_suspension.py`, the nested group's section.
