from perf.c11 import used_daemon as study


def test_a_row_holds_the_middle_of_each_probe_and_what_the_daemon_held():
    row = dict(edits=25, videos=8, projectile=[.86, .9, .84], raindrop=[2.5, 9., 2.4], picture=[.1, .12, .09, .5, .11], memory_mb=3456, gpu_mb=14303, others=.26)
    head, rule, line = study.table(dict(probes=study.PROBES, rows=[row]))
    assert line == "| 25 | 8 | 0.86 | 2.50 | 0.11 | 3,456 | 14,303 | 0.3 |"
    assert head.count("|") == rule.count("|") == line.count("|")


def test_no_edit_of_a_day_comes_twice():
    """A daemon that has seen a text answers from what it kept."""
    for name in (*study.EDITED, "vertex_form"):
        _, _, old, new = study.edit_preview.SCENES[name]
        assert len({new.format(k + 16) for k in range(1, 256-16)}) == 256-17
