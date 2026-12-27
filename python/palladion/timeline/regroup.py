"""A group's members changed at a line after a play.

What came before the line goes by the members the group had then. Each earlier play is given a
stand-in for the group, which keeps them, and so are the scene's lists and an updater's function,
which asks the group as it runs: until the line it runs as it was, among the members of then, and
from the line on it is attached anew. The author's group goes on with the new members. What joins a
group that is on the stage comes on at the line, and what is in no other group there goes off."""

from __future__ import annotations

import contextlib
import functools
import types
import weakref
from dataclasses import replace

from palladion.core.nodes import outline_exprs
from palladion.core.properties import PLACING
from palladion.expr.containers import mapped
from palladion.ir.diagnostics import DiagnosticError

_THEN: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()  # a function as it ran until a line -> `then`
_NONE: dict = {}


def then(fn) -> dict:
    """What `fn`, an updater's or a `Do`'s function, meets where it asks for a group whose members a later line
    changed: `id(group) -> (group, its stand-in)`."""
    fn = _bare(fn)
    return _THEN.get(fn, _NONE) if isinstance(fn, types.FunctionType) else _NONE


def _bare(fn):
    while isinstance(fn, (types.MethodType, functools.partial)):
        fn = fn.__func__ if isinstance(fn, types.MethodType) else fn.func
    return fn


@contextlib.contextmanager
def as_then(fns, changed):
    """While held, the groups themselves have the members `fns` go by (a stepped bake runs them on the author's
    own objects). `changed` is told `(group, the names of what was changed on it)` before and after."""
    groups = {k: x for fn in fns for k, x in then(fn).items()}
    if not groups:
        yield
        return
    names = ("_submobjects", "_members_view")
    was = {k: {n: vars(h).get(n) for n in names} for k, (h, _) in groups.items()}

    def put(give):
        from palladion.mobject.handle import MEMBERSHIP

        MEMBERSHIP[0] += 1
        for k, (h, _) in groups.items():
            for n, v in give(k).items():
                if n in vars(h):
                    vars(h)[n] = v
        changed([(h, names) for h, _ in groups.values()])

    def then_members(k):
        members = groups[k][1]._submobjects
        return {"_submobjects": members, "_members_view": groups[k][1].submobjects if was[k]["_members_view"] is not None
                else None}

    put(then_members)
    try:
        yield
    finally:
        put(was.__getitem__)


class Regrouping:
    """Around an edit of `group`'s members by the author, at the script line of `state`."""

    def __init__(self, state, group):
        self.state, self.group = state, group

    def __enter__(self):
        groups = above(self.group)
        for h in groups:
            if h.node is not None and h._owns_members() and ("_taken_by" in vars(h) or self.state.facts.on_stage(h)):
                refuse_owner(self.group, h)
        self.shown = [h for h in groups if self.state.facts.on_stage(h)]  # as its members of now have it
        self.again = _set_apart(self.state, groups)
        self.before = list(self.group._submobjects)

    def __exit__(self, kind, *_):
        if kind is None:
            _comes_and_goes(self.state, self.group, self.before, self.shown)
            if not self.shown:
                self.state.facts.unlisted[id(self.group)] = self.group
            if (shadow := self.state.memo.get(id(self.group))) is not None:
                shadow._submobjects = [self.state.touch(m) for m in self.group._submobjects]
            _follow_anew(self.state, self.group)
        for item in self.again():
            self.state._scene()._at_line(item)


def _comes_and_goes(state, group, before: list, shown: list) -> None:
    after = group._submobjects
    if not shown:
        return
    scene = state._scene()
    from palladion.animation.remove import Remove

    joins = [m for m in after if not any(m is x for x in before)] if shown[0] is group else []  # else it is off the stage
    stay = [m for m in after if any(m is x for x in before)]
    moved = [id(m) for m in stay] != [id(m) for m in before if any(m is x for x in after)]
    # What stands before a member in the group lies under it; what joins at the end comes on in front, or, of an
    # object that draws something itself, directly over it.
    last = max((k for k, m in enumerate(after) if any(m is x for x in stay)), default=0)
    says = [("order", m, ("under", after[k + 1])) for k, m in reversed(list(enumerate(after[:last])))
            if moved or any(m is x for x in joins)]
    if group.node is not None:
        says += [("order", m, ("over", over)) for over, m in zip([group, *after], after) if any(m is x for x in joins)
                 and all(m is not said[1] for said in says)]
    item = _listed(shown[-1], *joins)  # the outermost, whose slots its members are in
    item._says = says
    scene._at_line(item)
    if leaves := [m for m in before if not any(m is x for x in after) and state.facts.there(m)
                  and not state.facts.on_stage(m)]:
        scene._at_line(Remove(*leaves))


def _follow_anew(state, group) -> None:
    """What follows the box of a group follows, from here on, the box of the members it now has."""
    from palladion import expr as X
    from palladion.animation.add import _Say
    from palladion.animation.follows import Follows
    from palladion.mobject.animate import RoleBox, _Views
    from palladion.mobject.handle import Mobject
    from palladion.mobject.values import lin_reduce

    from .presence import _subtree

    ids = {id(h) for h in above(group) if "_stood" in vars(h)}

    def anew(e):
        r = e.owner
        if e.op == X.Op.Read and isinstance(r, RoleBox) and id(r.role) in ids and r.epoch < len(vars(r.role)["_stood"]):
            views = _Views(captured=False)
            views.attachment = r.attachment
            if not (boxes := r.role._carriers() and views.view(r.role)._boxes(r.channel.removesuffix("_box"))):
                raise LookupError
            low = r.component < 3
            value = lin_reduce([(lo if low else hi)[r.component % 3] for lo, hi in boxes], low).value()
            return value if r.frame is None else X.replace_leaves((value,), lambda x: X.read(
                replace(x.owner, frame=r.frame)) if x.op == X.Op.Read else None)[0]

    scene, handles = state._scene(), {}
    for h in (*scene._handles, *(h for it in _items(scene._plays) for h in it._handles()), *state.controls.values()):
        for m in h.get_family() if ids else ():
            handles.setdefault(id(m.node), m)
    seen = set()
    for top in [*state._sources.values(), *state._read.values()] if ids else ():
        h, sets, says = handles.get(id(top)) or Mobject(top), [], []
        for n in _subtree(top):
            if id(n) in seen:
                continue
            seen.add(id(n))
            by = state.memo.get(id(n), n)
            for prop, exprs in (*by.authored_exprs(), (None, list(outline_exprs(by)))):
                try:
                    new = X.replace_leaves(exprs, anew)
                except LookupError:
                    _stop(group, f"{h!r} follows its box, and it holds nothing from here on: have that follow "
                                 "something else first")
                if all(a is b for a, b in zip(new, exprs)):
                    continue
                if prop is None:
                    _stop(group, f"the shape of {h!r} follows its box, which only a shape's making can say: give the "
                                 "group its members before the first play, hidden (`x.visible = False`, and "
                                 "`x.visible = True` here)")
                had = by.base(prop)
                had = had if isinstance(had, tuple) else (had,)
                put = {id(a): b for a, b in zip(exprs, new)}
                value = tuple(put.get(id(v), v) for v in had)
                if prop in ("visible", "z_index"):
                    says.append((prop, h, value[0] > .5 if prop == "visible" else value[0]))
                else:
                    held = {p: v if isinstance(v := by.base(p), tuple) else (v,) for p in PLACING}
                    sets.append((h, n, prop, value, held))
        if sets:
            now = state.copy_for(h, "add", placing=True)
            for real, copy in zip(_subtree(h.node), _subtree(now.node)):
                for _, n, prop, value, _ in sets:
                    if n is real:
                        setattr(copy, prop, value if len(value) > 1 else value[0])
            item = Follows(h, sets, now, [(h, now)], "always")
            scene._at_line(item)
        if says:
            item = _Say(h)
            item._says = says
            scene._at_line(item)


def above(group) -> list:
    """`group` and the groups that hold it, at any depth, from the inside out."""
    out, stack = [], [group]
    while stack:
        h = stack.pop(0)
        if any(h is x for x in out):
            continue
        out.append(h)
        for ref in list(h._parents.values()):
            p = ref()
            if p is not None and any(m is h for m in p._submobjects):
                stack.append(p)
    return out


def _stop(group, why: str):
    from palladion.expr import call_site

    raise DiagnosticError("SCENE_EDIT_AFTER_PLAY", f"the members of {group!r} are changed after a play, and {why}",
                          *call_site())


def refuse_owner(group, owner) -> None:
    """`group` is `owner`, or in it: an object that draws its members in a node of its own."""
    _stop(group, f"{'it' if owner is group else repr(owner)} is drawn as one, with the members it had at the first play: "
                 "give it the new one before that, hidden (`x.visible = False`, and `x.visible = True` here), or put "
                 "it on the scene beside it (`scene.add(x)`, here)")


def _set_apart(state, groups: list):
    """Gives what came before this line a stand-in for each of `groups` (one whose members change, and what holds
    it), with the members they had; each itself takes what now stands in its slots. Returns what gives the plays
    that take off the updaters which went by them and attach them anew."""
    from palladion.mobject.handle import _register_taker

    from .asked import reaches

    scene, ids = state._scene(), {id(h) for h in groups}
    carriers = state.with_updaters()
    asks = {id(fn): fn for x in carriers for fn in _functions(state, x) if not then(fn) and reaches([fn], ids)}
    dos = [it for it in _items(scene._plays) if type(it).__name__ == "Do" and not then(it.fn) and reaches([it.fn], ids)]
    listed = {id(h) for it in _items(scene._plays) for h in vars(it).get("_subjects_given") or ()}
    in_slots = None if state._occupants is None else state._occupants.held  # which goes by the members of then
    held = [h for h in groups if asks or dos or in_slots is not None or "_taken_by" in vars(h) or id(h) in listed or any(
        x is h for x in carriers) or any(id(m.node) in state._read for m in h.get_family())]
    if not held:
        return list
    now = {id(h): list(in_slots[id(h)].members) if in_slots and id(h) in in_slots else None for h in held}
    running = {id(x): (x, *_running(state, x)) for x in carriers}
    old = {id(h): object.__new__(type(h)) for h in held}
    for h in held:  # each names the stand-ins of the others
        data = vars(old[id(h)])
        data.update(mapped({k: v for k, v in vars(h).items() if k != "_members_view"}, {}, dict(old)))
        data["_submobjects"] = [old.get(id(m), m) for m in h._submobjects]
        data["_parents"] = {}
        data["_stood"] = list(vars(h).get("_stood", ()))
    for h in held:
        for m in vars(old[id(h)])["_submobjects"]:
            m._parents[id(old[id(h)])] = weakref.ref(old[id(h)])
    for item in _items(scene._plays):
        _rebind(item, old)
    for name in ("_handles", "_foreground"):
        setattr(scene, name, [old.get(id(h), h) for h in getattr(scene, name)])
    scene._manim = scene._manim.rebound(old)
    state.regrouped(old)
    earlier = {id(h): (h, old[id(h)]) for h in held}
    for goes_by in state.then:
        for k, x in earlier.items():
            goes_by.setdefault(k, x)
    state.then.append(earlier)
    ran = {k: _as_it_ran(fn, earlier, groups[0]) for k, fn in asks.items()}
    for h in held:
        for name in ("_updaters", "_pending_calls", "_calls_made_at_the_line"):
            if name in vars(h):
                vars(old[id(h)])[name] = list(vars(h).pop(name))
        vars(h).setdefault("_stood", []).append(old[id(h)])
    for x in carriers:
        _give_functions(old.get(id(x), x), ran)
    for item in _items(scene._plays):
        if (fn := vars(item).get("update_function")) is not None and id(fn) in ran:
            vars(item)["update_function"] = ran[id(fn)]
    for item in dos:
        vars(item)["fn"] = _as_it_ran(item.fn, earlier, groups[0])
    for h in held:
        vars(h).pop("_taken_by", None)
        if h.node is not None:
            _register_taker(old[id(h)])  # an edit of its base is still the film's
        if (members := now[id(h)]) is not None:
            from palladion.mobject.membership import link

            link(h, h._submobjects, members)
            h._submobjects = members
            h._sync_members_view()

    def again():
        from palladion.animation import updaters as U

        out = []
        shown = [h for h in groups if state.facts.on_stage(h)]
        for x, on, suspended in running.values():
            if id(x) in old:
                if on or suspended:
                    if shown:  # an updater runs on what is on the scene's lists, by name
                        out.append(_listed(shown.pop()))
                        shown = []
                    out += [U.ClearUpdaters(old[id(x)], recursive=False), *(U.AddUpdater(x, fn) for fn in on)]
                    out += [U.SuspendUpdating(x, recursive=False)] if suspended else []
                continue
            for k, fn in enumerate(on):
                if id(fn) in ran:
                    out += [U.RemoveUpdater(x, ran[id(fn)]), U.AddUpdater(x, fn, index=k)]
        return out

    return again


def list_anew(state, item) -> list:
    """What names, before a play in which one object takes another's place, the groups that are on the stage again and
    changed their members while they were not."""
    from .facts import swap

    groups = state.facts.unlisted
    if not groups or all(swap(it) is None for it in _items([item])):
        return []
    there = [h for h in groups.values() if state.facts.on_stage(h)]
    for h in there:
        del groups[id(h)]
    return [_listed(next(g for g in reversed(above(h)) if state.facts.on_stage(g))) for h in there]


def _listed(group, *joins):
    """Names `group`, which is on the stage, to what goes by the scene's lists, and brings `joins` on."""
    from palladion.animation.add import Add

    item = Add(*joins or (group,))
    item.introducer, item._subjects_given = bool(joins), (group,)
    return item


# -- the updaters ------------------------------------------------------------------------------------
def _functions(state, x) -> list:
    from palladion.animation.updaters import _events

    return [fn for fn in (*(e.fn for e in _events(x)), *(fn for _, _, fn, _, _ in state._items_on(x))) if fn is not None]


def _running(state, x) -> tuple:
    """`x`'s updaters in force at this line, in order, and whether they are suspended."""
    from palladion.animation.updaters import _events

    on, suspended = [], False
    for kind, fn, index in (*((e.kind, e.fn, e.index) for e in _events(x)),
                            *((kind, fn, item.index) for _, kind, fn, _, item in state._items_on(x))):
        if kind == "add":
            on.insert(len(on) if index is None else index, fn)
        elif kind == "remove":
            on = [f for f in on if not f == fn]
        elif kind == "clear":
            on = []
        else:
            suspended = kind == "suspend"
    return on, suspended


def _give_functions(x, ran: dict) -> None:
    from dataclasses import replace

    data = vars(x)
    if "_updaters" in data:
        data["_updaters"] = [(replace(e, fn=ran[id(e.fn)]) if id(e.fn) in ran else e, own) for e, own in data["_updaters"]]
    if "_pending_calls" in data:
        data["_pending_calls"] = [replace(p, fn=ran[id(p.fn)]) if id(p.fn) in ran else p for p in data["_pending_calls"]]
    if "_calls_made_at_the_line" in data:
        data["_calls_made_at_the_line"] = [(n, ran.get(id(fn), fn)) for n, fn in data["_calls_made_at_the_line"]]


def _as_it_ran(fn, goes_by: dict, group):
    """A function of its own that does what `fn` does, among the members `goes_by` has."""
    if isinstance(fn, types.MethodType):
        return types.MethodType(_as_it_ran(fn.__func__, goes_by, group), fn.__self__)
    if isinstance(fn, functools.partial):
        return functools.partial(_as_it_ran(fn.func, goes_by, group), *fn.args, **fn.keywords)
    if not isinstance(fn, types.FunctionType):
        _stop(group, f"{fn!r}, which an updater runs and which reads it, is no function whose reads can be told apart "
                     "before and after this line: write it as a function (`lambda m: ...`)")
    out = types.FunctionType(fn.__code__, fn.__globals__, fn.__name__, fn.__defaults__, fn.__closure__)
    functools.update_wrapper(out, fn)
    del out.__wrapped__
    out.__kwdefaults__ = fn.__kwdefaults__
    _THEN[out] = goes_by
    return out


def _items(plays) -> list:
    from .animation import held

    out, stack = [], list(plays)
    while stack:
        out.append(it := stack.pop())
        stack.extend(held(it))
        if (anim := vars(it).get("anim")) is not None and all(anim is not x for x in stack):
            stack.append(anim)
    return out


def _rebind(item, old: dict) -> None:
    """Has a play name the stand-ins."""
    from palladion.mobject.animate import AnimationBuilder

    data, memo = vars(item), dict(old)
    for name, v in list(data.items()):
        if name not in ("items", "animations", "_views"):
            data[name] = mapped(v, {}, memo)
    if isinstance(item, AnimationBuilder):
        views = item._views.views
        for key in [k for k in views if k in old]:
            view = views.pop(key)
            vars(view)["_real"] = old[key]
            views[id(old[key])] = view
