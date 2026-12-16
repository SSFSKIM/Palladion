"""Traced updaters under `Scene(frame_clock="manim")`: every run refused by name (C3's ruling on
V5's clock lift: no updater call is served on Manim's clock until a design executes the release's
boundary sequence).

The producer (`calls`) executes the release's loop first and records every call Manim makes:
its frame, its `dt`, its run (`calls._Trace.frames`), or none (`calls._Trace.uncovered`). So
the refusal names what Manim does with each run, and a call no run holds is refused by itself
(`_refuse_uncovered`): no call Manim makes is dropped unnamed. Each refusal is `clock_only`,
with the default clock as its remedy (`updaters.exact_remedy`), so a scene of the play form
builds on that clock instead (V3's `timeline.clock_fallback`)."""

from __future__ import annotations


def _when(compiler, frame: int) -> str:
    fps = float(compiler.s.frame_rate)
    return f"frame {frame} ({frame / fps:.4g} s)"


def refuse(compiler, schedule) -> None:
    """Refuses the scene's traced updaters on Manim's frame clock: a call no run holds first
    (`_refuse_uncovered`), then the first run in Manim's update order, by name, with what Manim
    does with it (its calls' count and first frame). A scene whose updater items attach nothing
    and whose producer records no call builds: Manim calls nothing there."""
    from . import calls
    from .updaters import UpdaterRefused, _and, _updater_name, _where, clock_only, exact_remedy

    runs = list(schedule.runs())
    t = calls._trace(schedule)  # its own refusals (a call on a play's copy, an unlisted handle) raise here
    remedy = exact_remedy(compiler, schedule)
    _refuse_uncovered(compiler, t, remedy)
    if not runs:
        return
    frames: dict = {}  # id(run) -> the frames of its calls, one per call
    for frame in sorted(t.frames):
        for run, _ in t.frames[frame]:
            frames.setdefault(id(run), []).append(frame)
    run = min(runs, key=schedule.place)
    site = run.entries[0][2]
    names = _and(list(dict.fromkeys(_updater_name(f) for _, f, _ in run.entries)))
    got = frames.get(id(run), [])
    fact = (f"Manim calls {'it' if len(run.entries) == 1 else 'them'} {len(got)} time{'s' if len(got) != 1 else ''}, "
            f"first at {_when(compiler, got[0])}" if got else "Manim makes no call of it in this scene")
    raise clock_only(UpdaterRefused(
        f"{names}, attached to {run.handle!r} at {_where(site)}, runs on Manim's frame clock "
        f"(frame_clock='manim'), where {fact}, and this build does not yet draw an updater's calls on that clock. "
        f"{remedy}"))


def _refuse_uncovered(compiler, t, remedy: str) -> None:
    """A call the producer records that no run of its updater holds (`calls._Trace.uncovered`):
    Manim makes it, and nothing in this build names it otherwise. One the script's line already
    made is not one (`updaters._call_now`)."""
    from .updaters import UpdaterRefused, _updater_name, clock_only, made_at_the_line

    for rec in t.uncovered:
        if rec.event is not None and any(n == rec.event and f == rec.fn for n, f in made_at_the_line(rec.handle)):
            continue  # by its event in the script, never by its function alone, which a later call can share
        why = {"call_updater": "the call add_updater(..., call_updater=True) makes when it attaches it",
               "body_resume": "the call resume_updating makes"}.get(rec.phase, "a call of Manim's frame loop")
        raise clock_only(UpdaterRefused(
            f"this build cannot reproduce Manim's updater calls at {_when(compiler, rec.frame)}: Manim calls "
            f"{_updater_name(rec.fn)} on {rec.handle!r} there ({why}), where no span of time over which "
            f"{_updater_name(rec.fn)} stays attached to {rec.handle!r} begins or runs (it is removed, cleared or "
            "suspended at the same instant), and on Manim's frame clock (frame_clock='manim') this build does not "
            f"yet draw an updater's calls. {remedy}"))
