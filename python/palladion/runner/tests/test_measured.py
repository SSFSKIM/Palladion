"""What a scene's earlier runs measured answers its next run (`palladion.runner.measured`)."""

from __future__ import annotations

import pytest

from palladion.client import Client, Roots
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.typeset import TypesetRequest
from palladion.runner.measure import DaemonMeasure
from palladion.runner import measured
from palladion.runner.measured import Measured

from .test_runner import needs_daemon, runtime  # noqa: F401 (fixture)


class Counted:
    """A client that notes the items it was asked for."""

    def __init__(self, client, build=None):
        self.client, self.build_id, self.asked = client, build or client.build_id, []

    def measure(self, items):
        self.asked += [i.source for i in items]
        return self.client.measure(items)


@pytest.fixture
def client(tmp_path, runtime):  # noqa: F811
    c = Client(roots=Roots.for_project(tmp_path)).connect()
    yield c
    c.close()


def requests(word="speed"):
    return [TypesetRequest("math", r"\frac{a}{b}"), TypesetRequest("text", word),
            TypesetRequest("text", word, weight=700, italic=True), TypesetRequest("tex", "so $x^2$ is", markers=(3,))]


def a_run(tmp_path, client, asked, build=None):
    """What one run of the script gets for `asked`, and what it had to ask the daemon."""
    counted = Counted(client, build)
    kept = Measured(tmp_path / "scene.py", tmp_path / "cache")
    p = DaemonMeasure(lambda: counted, kept)
    got = [(p.ink_box(r), p.structure(r)) for r in asked]
    kept.save()
    return got, counted.asked


@needs_daemon
def test_the_next_run_gets_the_same_answers_without_the_daemon(tmp_path, client):
    first, asked = a_run(tmp_path, client, requests())
    assert len(asked) == 8
    plain = DaemonMeasure(lambda: client)
    assert first == [(plain.ink_box(r), plain.structure(r)) for r in requests()]
    again, asked = a_run(tmp_path, client, requests())
    assert again == first and repr(again) == repr(first) and asked == []


@needs_daemon
def test_an_edited_text_alone_is_asked_for(tmp_path, client):
    a_run(tmp_path, client, requests())
    got, asked = a_run(tmp_path, client, requests("velocity"))
    assert asked == ["velocity"] * 4
    plain = DaemonMeasure(lambda: client)
    assert got == [(plain.ink_box(r), plain.structure(r)) for r in requests("velocity")]
    assert a_run(tmp_path, client, requests())[1] == []  # the edit taken back


@needs_daemon
def test_another_build_of_the_daemon_is_asked_again(tmp_path, client):
    a_run(tmp_path, client, requests())
    assert len(a_run(tmp_path, client, requests(), build="another")[1]) == 8


@needs_daemon
def test_changed_code_between_the_reply_and_the_answer_is_asked_again(tmp_path, client, monkeypatch):
    a_run(tmp_path, client, requests())
    monkeypatch.setattr(measured, "_code", lambda: b"another")
    assert len(a_run(tmp_path, client, requests())[1]) == 8


@needs_daemon
@pytest.mark.parametrize("harm", [lambda b: b[:-1], lambda b: b[:40] + bytes([b[40] ^ 1]) + b[41:], lambda b: b""])
def test_a_harmed_file_is_no_file(tmp_path, client, harm):
    first, _ = a_run(tmp_path, client, requests())
    [file] = (tmp_path / "cache" / "measured").iterdir()
    file.write_bytes(harm(file.read_bytes()))
    got, asked = a_run(tmp_path, client, requests())
    assert got == first and len(asked) == 8


@needs_daemon
def test_a_refusal_is_not_kept(tmp_path, client):
    bad = TypesetRequest("text", "x 中")
    for _ in range(2):
        with pytest.raises(DiagnosticError):
            a_run(tmp_path, client, [bad])


def test_a_directory_that_cannot_be_written_fails_nothing(tmp_path):
    (tmp_path / "cache").write_text("a file where the directory should be")
    kept = Measured(tmp_path / "scene.py", tmp_path / "cache").open("build")
    kept.put(("text",), (0.0, 0.0, 1.0, 1.0))
    kept.save()
    assert kept.get(("text",)) == (0.0, 0.0, 1.0, 1.0)


@needs_daemon
def test_a_layout_is_kept_too_and_another_one_is_asked_for(tmp_path, client):
    import palladion as P
    from palladion.mobject import using_measure_provider

    class Calls(Counted):
        def call(self, job, *args, **kw):
            self.asked.append(job)
            return self.client.call(job, *args, **kw)

        def __getattr__(self, name):
            return getattr(self.client, name)

    def a_run(gap, build=None, key="words", lines=0, letter=False):
        counted, kept = Calls(client, build), Measured(tmp_path / "scene.py", tmp_path / "cache")
        with using_measure_provider(DaemonMeasure(lambda: counted, kept)):
            made = {"P": P, "key": key, "gap": gap, "width": None if letter else 2.}
            exec(compile("\n"*lines + """
text = P.Text("One two three four five six seven", key=key, font_size=24)
row = P.Flex(text, P.Square(key="box"), direction="column", width=width, gap=gap, align="stretch", key="row")
""", str(tmp_path / "scene.py"), "exec"), made)
            text, row = made["text"], made["row"]
            if letter:
                text[0].shift(.1*P.UP)
            got = [float(v) for v in (row.height, text.width, text.height, text.get_y())]
        kept.save()
        return got, counted.asked.count("layout_boxes")

    first, asked = a_run(.5)
    assert asked == 1 and a_run(.5) == (first, 0)
    other, asked = a_run(1.)
    assert asked == 1 and other != first
    assert a_run(.5) == (first, 0) and a_run(1.) == (other, 0)
    # Its lines and names say nothing of its boxes: an edit above it moves the one, and asks for nothing.
    assert a_run(.5, lines=7, key="others") == (first, 0)
    moved, asked = a_run(.5, letter=True)  # with a letter of its own its wire names it
    assert asked == 1 and a_run(.5, lines=7, key="others", letter=True) == (moved, 0)
    assert a_run(1., build="another") == (other, 1)
