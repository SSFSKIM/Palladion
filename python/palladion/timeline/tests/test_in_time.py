"""What is looked up by its time is what a look at every one of them finds."""

from __future__ import annotations

import random
from bisect import insort

import palladion as P
from palladion.core.clips_by_frame import ClipsByFrame
from palladion.timeline.in_time import InTime


def test_the_last_that_began_is_found_in_a_list_that_grows_at_its_end_and_within() -> None:
    r = random.Random(4)
    for astray in (0., .02) * 20:
        line, its = InTime(lambda a, b: a < b), []
        for _ in range(60):
            if r.random() < astray:
                its.insert(r.randrange(len(its) + 1), r.random())
            else:
                insort(its, r.random())
            at = r.random()
            n = line.count(its, lambda x: x < at)
            if len(its) >= 8 and its == sorted(its):
                assert n == sum(x < at for x in its)
            else:
                assert n is None


def test_the_clips_about_some_frames_are_those_that_a_look_at_each_finds() -> None:
    r = random.Random(7)
    s = P.Scene(fps=30)
    x = P.Square()
    s.add(x)
    node, core, frames = x.node, s.core, {}
    find = ClipsByFrame(lambda iv: frames[id(iv)])

    def write() -> None:
        a = r.randrange(3000)
        iv = core.beat(1.)
        frames[id(iv)] = None if r.random() < .05 else (a, a + r.choice([0, 1, 40, 2000]))
        prop = r.choice(["opacity", "stroke_opacity"])
        node.tween(prop, to=r.random(), during=iv)

    for k in range(400):
        write()
        if k % 7 == 3:
            node.drop_clip(r.choice(node.clips()))
        if k % 11 == 5:
            node.put_clip_for(r.choice(node.clips()[:-1]))
        a, prop = r.randrange(3000), r.choice(["opacity", "stroke_opacity"])
        b = a + r.choice([0, 3, 500])
        got = find.about(node, prop, a, b)
        assert [c for c in got if (f := frames[id(c.interval)]) is None or f[0] <= b and f[1] >= a] == [
            c for c in node.clips(prop) if (f := frames[id(c.interval)]) is None or f[0] <= b and f[1] >= a]
