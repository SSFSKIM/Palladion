"""Static layout reads through the production daemon, not recorded boxes."""

import subprocess
import sys

from .test_runner import needs_daemon, runtime  # noqa: F401


@needs_daemon
def test_a_script_reads_a_finished_row_before_run(tmp_path, runtime):
    script = tmp_path / "row.py"
    script.write_text("""import palladion as P
from palladion.ir.diagnostics import DiagnosticError
scene = P.Scene(fps=30)
a, b = P.Square(side_length=2, key="a"), P.Square(side_length=1, key="b")
with P.Flex(gap=.5, key="row") as row:
    row.add(a, b)
    try:
        float(a.width)
    except DiagnosticError as e:
        assert e.code == "UNFINISHED_LAYOUT_READ"
    else:
        raise AssertionError("open layout read escaped")
assert float(a.width) == 2 and bool(a.width)
assert a.get_x() == -.75 and b.get_x() == 1.25
assert row.width == 3.5 and row.height == 2
row.layout(gap=1)
assert row.width == 4 and a.get_x() == -1
scene.add(row)
scene.wait(.5)
P.run(scene)
""")
    out = tmp_path / "result"
    p = subprocess.run([sys.executable, script, "--build", "--out", out], capture_output=True, text=True)
    assert p.returncode == 0, p.stderr
    assert (out / "row.pldn").is_file()


@needs_daemon
def test_wrapped_text_reads_its_new_lines_not_its_original_line_or_border_box(tmp_path, runtime):
    script = tmp_path / "wrap.py"
    script.write_text("""import palladion as P
text = P.Text("One two three four five six seven eight nine", key="words", font_size=24)
full = text.width
assert full > 6
row = P.Flex(text, direction="column", width=2., align="stretch", key="row")
assert 1.5 < text.width < row.width == 2, (text.width, row.width)
assert text.height > 1 and abs(text.get_x()) < .4, (text.height, text.get_x())
narrow = text.height
row.layout(width=4.)
assert text.height < narrow and 3 < text.width < 4
row.layout(width=8.)
assert abs(text.width - full) < 1e-5
scene = P.Scene(fps=30)
scene.add(row)
scene.wait(.5)
P.run(scene)
""")
    p = subprocess.run([sys.executable, script, "--build", "--out", tmp_path / "result"],
                       capture_output=True, text=True)
    assert p.returncode == 0, p.stderr


@needs_daemon
def test_measured_child_boxes_match_the_actual_sdk_package_bit_for_bit(tmp_path, runtime):
    import struct

    import palladion as P
    from palladion import runner
    from palladion.client import Client, Roots
    from palladion.layout import measure
    from palladion.layout.tests.wire import Package
    from palladion.mobject import using_measure_provider
    from palladion.runner.measure import DaemonMeasure

    scene = P.Scene(fps=30)
    with Client(roots=Roots.for_project(tmp_path)) as client, using_measure_provider(DaemonMeasure(client.connect)):
        words = P.Text("One two three four five six seven eight nine", font_size=24, key="words")
        col = P.Flex(words, P.Square(side_length=.5, key="dot"), direction="column",
                     width=2., align="stretch", key="col")
        col.scale(1.25)
        tri = P.Triangle(key="tri").rotate(.38)
        eq = P.MathTex("a+b", key="sum")
        row = P.Grid(col, tri, eq, columns=2, column_gap=.25, row_gap=.5, key="grid")
        row.reorder(tri, col, eq)
        scene.add(row)
        scene.wait(.5)
        measured = measure.solve(row, "all entries")
        expected = {h.node.key: measured[id(h.node)] for h in (col, words, col.submobjects[1], tri, eq)}
        assert runner.run(scene, ["--build", "--out", str(tmp_path / "out")],
                          script=tmp_path / "grid.py") == runner.EXIT_OK
    built = Package((tmp_path / "out/grid.pldn").read_bytes())
    baked = built.pkg.Baked()
    actual = {}
    for i in range(baked.LayoutLength()):
        b = baked.Layout(i)
        actual[built.keys[b.Node()]] = (b.Min().X(), b.Min().Y(), b.Max().X(), b.Max().Y(),
                                        b.Origin().X(), b.Origin().Y(), b.Baseline())
    assert set(actual) == set(expected)
    for name, box in expected.items():
        assert struct.pack("<7d", *box) == struct.pack("<7d", *actual[name]), name


@needs_daemon
def test_layout_cache_uses_geometry_not_rest_bounds_and_stays_with_one_engine(tmp_path, runtime, monkeypatch):
    import palladion as P
    from palladion.client import Client, Roots, protocol
    from palladion.mobject import using_measure_provider
    from palladion.runner.measure import DaemonMeasure

    with Client(roots=Roots.for_project(tmp_path)) as client, using_measure_provider(DaemonMeasure(client.connect)):
        tri = P.VMobject().set_points_as_corners([(0, 0, 0), (2, 0, 0), (0, 1, 0), (0, 0, 0)])
        tri.node.angle = .6
        row = P.Flex(tri)
        calls = []
        real = client.call

        def observed(job, *args, **kw):
            if job == "layout_boxes":
                calls.append(job)
            return real(job, *args, **kw)

        monkeypatch.setattr(client, "call", observed)
        before = row.width
        assert row.width == before and len(calls) == 1
        tri.set_points_as_corners([(0, 0, 0), (2, 0, 0), (2, 1, 0), (0, 0, 0)])
        after = row.width
        assert after < before and len(calls) == 2
        # Same client and serialized question: exercise both parts of
        # measurement identity on an already connected socket.
        with monkeypatch.context() as patch:
            patch.setattr(client, "build_id", "a" * 64)
            assert row.width == after and len(calls) == 3
            patch.setattr(protocol, "protocol_id", lambda: "b" * 64)
            assert row.width == after and len(calls) == 4


def test_missing_daemon_at_a_layout_read_reports_the_scene_line_and_daemon_status(tmp_path, monkeypatch):
    import json
    from palladion import runner

    script = tmp_path / "measure.py"
    script.write_text("import palladion as P\nscene = P.Scene(fps=30)\nrow = P.Flex(P.Square())\nprint(row.width)\nP.run(scene)\n")
    monkeypatch.setenv("PALLADION_DAEMON", str(tmp_path / "no-daemon"))
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(tmp_path / "rt"))
    p = subprocess.run([sys.executable, script, "--build", "--out", tmp_path / "out"],
                       capture_output=True, text=True)
    assert p.returncode == runner.EXIT_DAEMON, p.stderr
    error = json.loads((tmp_path / "out/report.json").read_text())["daemon_error"]
    assert "measure.py:4" in error and "no-daemon" in error and "layout" in error


@needs_daemon
def test_base_slots_are_local_and_survive_a_reorder_as_a_snapshot(tmp_path, runtime):
    import palladion as P
    from palladion.client import Client, Roots
    from palladion.mobject import using_measure_provider
    from palladion.runner.measure import DaemonMeasure

    with Client(roots=Roots.for_project(tmp_path)) as client, using_measure_provider(DaemonMeasure(client.connect)):
        a, b = P.Square(side_length=2), P.Square(side_length=1)
        row = P.Grid(a, b, columns=2, column_gap=.5, align="center").shift(P.RIGHT * 3)
        before = row.base_slots()
        assert a.get_x() == 3 + before[0][1].origin_x
        row.reorder(b, a)
        after = row.base_slots()
        assert [(h, s.x0, s.x1) for h, s in before] == [(a, -1.75, .25), (b, .75, 1.75)]
        assert [(h, s.x0, s.x1) for h, s in after] == [(b, -1.75, -.75), (a, -.25, 1.75)]


@needs_daemon
def test_reading_wrapped_ink_and_positions_reuses_one_wire_until_the_tree_changes(tmp_path, runtime, monkeypatch):
    import palladion as P
    from palladion.client import Client, Roots
    from palladion.layout import projection
    from palladion.mobject import using_measure_provider
    from palladion.runner.measure import DaemonMeasure

    writes = []
    emit = projection.layout_wire

    def count(slots):
        writes.append(len(slots))
        return emit(slots)

    monkeypatch.setattr(projection, "layout_wire", count)
    with Client(roots=Roots.for_project(tmp_path)) as client, using_measure_provider(DaemonMeasure(client.connect)):
        words = P.Text("A new line of text", font_size=24, key="words")
        dot = P.Square(side_length=.5)
        col = P.Flex(words, dot, width=2, direction="column", align="stretch")
        first = words.get_corner(P.DL)
        assert words.get_corner(P.DR)[0] > first[0]
        assert dot.get_y() < first[1]
        assert writes == [3]
        col.layout(width=5)
        assert words.get_corner(P.DR)[0] > 0
        assert writes == [3, 3]
        dot.node.angle = .4
        assert col.height > 0 and writes == [3, 3, 3]


def test_reads_in_two_threads_at_once_leave_the_next_read_to_see_an_edit():
    """What one read holds of a layout is its thread's own."""
    import threading
    import time

    import palladion as P
    from palladion.mobject import using_measure_provider

    class Slow:
        def ink_box(self, request):
            return 0., 0., 1., 1.

        def layout_boxes(self, request):
            time.sleep(.002)
            wide = 2. + (request.nodes[0].container.gap or 0.)
            return [(0., 0., wide, 1., 0., 0., 0.)] * len(request.nodes)

    with using_measure_provider(Slow()):
        def read():
            for gap in range(8):
                assert P.Flex(P.Square(), P.Square(), gap=gap).width == 2 + gap

        threads = [threading.Thread(target=read) for _ in range(4)]
        for t in threads:
            t.start()
        for t in threads:
            t.join()
        row = P.Flex(P.Square(), P.Square(), gap=1.)
        assert row.width == 3
        row.layout(gap=4.)
        assert row.width == 6


@needs_daemon
def test_a_layout_answered_from_an_earlier_run_is_let_go_with_its_container(tmp_path, runtime):
    import gc
    import weakref

    import palladion as P
    from palladion.client import Client, Roots
    from palladion.mobject import using_measure_provider
    from palladion.runner.measure import DaemonMeasure
    from palladion.runner.measured import Measured

    with Client(roots=Roots.for_project(tmp_path)) as client:
        for _ in range(2):  # asked, then kept
            kept = Measured(tmp_path / "scene.py", tmp_path / "cache")
            with using_measure_provider(DaemonMeasure(client.connect, kept)):
                row = P.Flex(P.Square(), P.Square(), gap=.5)
                assert row.width > 0
                gone = weakref.ref(row)
                del row
                gc.collect()
                assert gone() is None
            kept.save()
