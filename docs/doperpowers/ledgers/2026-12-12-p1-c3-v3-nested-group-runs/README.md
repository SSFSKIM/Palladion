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

The SDK's tests: `python/palladion/timeline/tests/test_suspension.py`, the nested group's section.
