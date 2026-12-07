"""The layout scorer's bookkeeping on synthetic references (no owner data): the rate's
denominator, failure classes, broken references, and where results may be written."""
import json
import os
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import score_manim as sm  # noqa: E402

EM = sm.EM_BP  # one em in the SVG's bp


def svg(body):
    return ("<svg xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' "
            f"width='20' height='10' viewBox='0 0 20 10' version='1.1'><defs/>{body}</svg>")


def drawn(tmp_path, name, body, width_em=1.0):
    """A sample entry whose reference is one substring box `width_em` wide and 0.5 em high."""
    tex = tmp_path / f"{name}.tex"
    tex.write_text("")
    (tmp_path / f"{name}.svg").write_text(body if body is not None else svg(
        f"<g id='unique000'><rect x='0' y='{-0.5 * EM}' width='{width_em * EM}' height='{0.5 * EM}'/></g>"))
    return {"tex": "x", "rep": str(tex), "groups": [["unique000", 0, 1]], "pre": ["amsmath"]}


def ours(status="ok", width=1.0):
    items = [{"rule": True, "s0": 0, "s1": 1, "kind": "Char", "text": None, "x": 0.0,
              "ink": [0.0, 0.0, width, 0.5], "font": None}] if status == "ok" else []
    return {"status": status, "items": items, "syntax": [[-1, 0, 1, "ScopeRoot"]]}


def test_a_registered_group_must_be_in_the_reference(tmp_path):
    # absent from the SVG, with no item of ours in its range: the reference is not the
    # string's, and the run aborts rather than pass the string on the groups it has
    absent = drawn(tmp_path, "a", None)
    absent["groups"].append(["unique001", 5, 6])
    with pytest.raises(sm.BrokenReference, match="unique001"):
        sm.score([absent], [ours()])
    with pytest.raises(sm.BrokenReference, match="unique001"):
        sm.score([absent], [ours("Compile")])
    # present without ink (an empty substring), and empty on our side too: scored
    empty = drawn(tmp_path, "b", svg(
        f"<g id='unique000'><rect x='0' y='{-0.5 * EM}' width='{EM}' height='{0.5 * EM}'/></g><g id='unique001'></g>"))
    empty["groups"].append(["unique001", 5, 6])
    rows = sm.score([empty], [ours()])
    assert rows[0]["passed"] and rows[0]["empty_groups"] == 1
    # present without ink while ours draws in its range: a missing group, a failure
    inked = ours()
    inked["items"].append(dict(inked["items"][0], s0=5, s1=6))
    rows = sm.score([empty], [inked])
    assert not rows[0]["passed"] and rows[0]["missing"] == ["unique001"]


def test_every_drawn_string_is_in_the_denominator(tmp_path):
    sample = [drawn(tmp_path, "a", None), drawn(tmp_path, "b", None, width_em=1.5),
              drawn(tmp_path, "c", None), drawn(tmp_path, "d", None)]
    rows = sm.score(sample, [ours(), ours(), ours("Compile"), ours("Glyph")])
    s = sm.summarize(1000, rows)
    assert (s["n"], s["pass"], s["fail"], s["measured"]) == (4, 1, 3, 2)
    assert s["rate"] == 0.25
    assert s["production_failures"] == {"production-Compile": 1, "production-Glyph": 1}
    assert s["fail_reasons"]["width"] == 1
    assert s["failure_profile"]["width"] == {"ours-narrower": 1}  # ours 1 em against 1.5 em
    assert s["failure_profile"]["set_text"] == 0 and s["failure_profile"]["multi_group"] == 0


def test_the_failure_profile_reads_only_measures(tmp_path):
    rows = sm.score([drawn(tmp_path, "a", None, width_em=0.5), drawn(tmp_path, "b", None)],
                    [ours(), dict(ours(), items=[dict(ours()["items"][0], ink=[0.0, 0.0, 1.0, 1.0],
                                                      font="PalladionText-Regular")])])
    p = sm.summarize(2, rows)["failure_profile"]
    assert p["width"] == {"ours-wider": 1} and p["height"] == {"ours-taller": 1} and p["set_text"] == 1


@pytest.mark.parametrize("body", [
    "missing",
    svg("<g transform='scale(2)'><rect x='0' y='0' width='1' height='1'/></g>"),
    svg("<path id='g0-1' d='M0 0A1 1 0 0 1 2 2Z'/><use x='0' y='0' xlink:href='#g0-1'/>"),
    svg("<circle cx='1' cy='1' r='1'/>"),
    svg("<use x='0' y='0' xlink:href='#nowhere'/>"),
    svg(""),
])
def test_a_broken_reference_aborts_the_score(tmp_path, body):
    entry = drawn(tmp_path, "a", None if body == "missing" else body)
    if body == "missing":
        os.remove(tmp_path / "a.svg")
    with pytest.raises(sm.BrokenReference):
        sm.score([entry], [ours()])
    with pytest.raises(sm.BrokenReference):  # also where our side failed
        sm.score([entry], [ours("Compile")])


def test_run_directories_are_fresh_and_private(tmp_path):
    a, b = sm.make_run_dir(str(tmp_path / "runs")), sm.make_run_dir(str(tmp_path / "runs"))
    assert a != b and os.stat(a).st_mode & 0o777 == 0o700
    sm.write_new(os.path.join(a, "x"), "1")
    with pytest.raises(FileExistsError):
        sm.write_new(os.path.join(a, "x"), "2")


def test_a_file_is_never_written_through_an_existing_entry(tmp_path):
    run = sm.make_run_dir(str(tmp_path / "runs"))
    elsewhere = tmp_path / "elsewhere"
    os.symlink(elsewhere, os.path.join(run, "scores.jsonl"))
    with pytest.raises(OSError):
        sm.write_new(os.path.join(run, "scores.jsonl"), "x")
    assert not elsewhere.exists()


def test_no_output_path_is_accepted(tmp_path):
    sample = tmp_path / "sample.json"
    sample.write_text(json.dumps({"population": 1, "sample": []}))
    sibling = tmp_path / "other-checkout" / "results"  # e.g. inside a sibling worktree
    with pytest.raises(SystemExit):
        sm.main([str(sample), str(sibling), "--bin", "/bin/true"])
    with pytest.raises(SystemExit):
        sm.main([str(sample), "--bin", "/bin/true", str(sibling)])
    assert not sibling.exists()


def test_without_the_owner_data_it_skips_loudly(tmp_path, capsys):
    # no sample file
    with pytest.raises(SystemExit) as e:
        sm.main([str(tmp_path / "absent.json"), "--bin", "/bin/false"])
    assert e.value.code == sm.SKIPPED and "SKIPPED" in capsys.readouterr().err
    # a sample whose references are all absent (the owner's Tex cache is elsewhere)
    gone = [{"tex": "x", "rep": str(tmp_path / f"cache/{n}.tex"), "groups": [], "pre": []} for n in "ab"]
    sample = tmp_path / "sample.json"
    sample.write_text(json.dumps({"population": 2, "sample": gone}))
    with pytest.raises(SystemExit) as e:
        sm.main([str(sample), "--bin", "/bin/false"])
    assert e.value.code == sm.SKIPPED and "SKIPPED" in capsys.readouterr().err


def test_partial_owner_data_is_still_broken(tmp_path):
    # one reference present, one missing: the run aborts with no score, it does not skip
    present = drawn(tmp_path, "a", None)
    absent = dict(present, rep=str(tmp_path / "gone.tex"))
    sample = tmp_path / "sample.json"
    sample.write_text(json.dumps({"population": 2, "sample": [present, absent]}))
    out = tmp_path / "items.jsonl"  # what the library would print for the two strings
    out.write_text("".join(json.dumps(dict(ours(), id=k)) + "\n" for k in range(2)))
    binary = tmp_path / "items.sh"
    binary.write_text(f"#!/bin/sh\ncat >/dev/null\ncat '{out}'\n")
    binary.chmod(0o755)
    with pytest.raises(SystemExit) as e:
        sm.main([str(sample), "--bin", str(binary)])
    assert e.value.code != sm.SKIPPED and "reference input broken" in str(e.value.code)


def test_a_fraction_rule_after_multibyte_text_counts_where_tex_ships_it():
    # offsets are UTF-8 bytes: the é before \frac is two bytes and one character
    tex = "\\text{é}+\\frac{u}{v}"
    raw = tex.encode("utf-8")
    cmd, num, den = raw.index(b"\\frac"), raw.index(b"{u"), raw.index(b"{v")
    groups = [["unique000", 0, num + 1], ["unique001", num + 1, den - 1], ["unique002", den - 1, len(raw)]]
    syntax = [[-1, 0, len(raw), "ScopeRoot"], [0, cmd, len(raw), "ItemCmd"], [1, cmd, num, "ClauseCommandName"],
              [1, num, den, "ClauseArgument"], [1, den, len(raw), "ClauseArgument"]]
    items = [{"rule": False, "s0": 6, "s1": 8, "ink": [0.0, 0.0, 0.5, 0.5]},
             {"rule": True, "s0": cmd, "s1": len(raw), "ink": [1.4, 0.2, 2.2, 0.24]}]
    shipped = sm.our_measure({"items": items, "syntax": syntax}, groups, centre=False, tex=tex)["groups"]
    assert "unique001" not in shipped and "unique002" in shipped  # the rule is with the denominator
    assert abs(shipped["unique002"][0] - 1.8) < 1e-9


def test_a_fraction_rule_counts_where_tex_ships_it():
    # \frac's rule is attributed to the whole construct; TeX ships it after the numerator,
    # so it belongs to the substring group open there (dvisvgm's grouping), not the
    # group holding `\frac`. A split composed for the rule: `c=\frac{` | `a+b` | `}{2}+d`.
    tex = "c=\\frac{a+b}{2}+d"
    cmd, num, den, end = tex.index("\\frac"), tex.index("{a"), tex.index("{2"), tex.index("+d")
    groups = [["unique000", 0, num + 1], ["unique001", num + 1, den - 1], ["unique002", den - 1, len(tex)]]
    syntax = [[-1, 0, len(tex), "ScopeRoot"], [0, cmd, end, "ItemCmd"], [1, cmd, num, "ClauseCommandName"],
              [1, num, den, "ClauseArgument"], [1, den, end, "ClauseArgument"]]
    glyph = lambda s0, x, y=0.0: {"rule": False, "s0": s0, "s1": s0 + 1, "ink": [x, y, x + 0.5, y + 0.5]}
    items = [glyph(0, 0.0), glyph(num + 1, 1.5, 0.6), glyph(den + 1, 1.9, -0.6),
             {"rule": True, "s0": cmd, "s1": end, "ink": [1.4, 0.2, 2.6, 0.24]}, glyph(end + 1, 3.0)]
    r = {"items": items, "syntax": syntax}
    shipped = sm.our_measure(r, groups, centre=False, tex=tex)["groups"]
    assert shipped["unique000"][0] == 0.25  # the rule is not in the first group
    assert shipped["unique001"][0] == 1.75  # nor in the numerator's
    assert abs(shipped["unique002"][0] - 2.45) < 1e-9  # it joins the denominator's group
    assert abs(sm.our_measure(r, groups, centre=False)["groups"]["unique000"][0] - 1.3) < 1e-9  # by start
