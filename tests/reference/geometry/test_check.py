"""check.py's judge on made errors: what it must refuse."""
import copy
import json
import sys
from pathlib import Path

import numpy as np
import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import cases  # noqa: E402
import check  # noqa: E402


def judged(leak):
    """A straight stroke whose butt end stands at x = 100.5, drawn right but for `leak` codes in the column after it."""
    d = cases.draw([cases.contour([[40, 100], [100.5, 100]], False)],
                   stroke={'width': 20, 'cap': 'butt', 'join': 'miter', 'miter': 4})
    cov = np.zeros((cases.H, cases.W))
    cov[90:110, 40:100], cov[90:110, 100] = 1, 0.5
    ref = np.repeat(cov[..., None], 4, axis=2)
    cand = ref.copy()
    cand[90:110, 101, :3] = leak / 255
    case = {'id': 'leak', 'family': 'stroke', 'judge': 'coverage', 'draws': [d]}
    return check.judge(case, ref, cov, cand, check.outline(check.own_pdl(d)))


def test_a_column_leaked_beside_a_straight_end_fails():
    assert judged(0)['pass']
    verdict = judged(20)
    assert not verdict['checks']['inside and outside']['pass']
    assert verdict['checks']['inside and outside']['at'][0] == 101


@pytest.mark.parametrize('listed', [[0, 2], [0, 1, 1, 2], [0, 1, 1], [0, 1, 2, 3]])
def test_a_dropped_or_repeated_frame_is_refused(tmp_path, listed):
    for frames in ([2, 0, 1], listed):
        for f in frames:
            (tmp_path / f'{f}.raw').write_bytes(bytes(cases.W * cases.H * 4))
        (tmp_path / 'frames.json').write_text(json.dumps({'frames': [{'frame': f, 'file': f'{f}.raw'} for f in frames]}))
        if frames is listed:
            with pytest.raises(check.CommandFailed, match='each of 0-2 once'):
                check.rendered(tmp_path, 3)
        else:
            assert [p.name for p in check.rendered(tmp_path, 3)] == ['0.raw', '1.raw', '2.raw']


def test_the_curve_band_is_a_line_of_pixels():
    line = np.array([[[10, 10.5], [20, 10.5], [30, 10.5], [40.5, 10.5]]])
    rows, columns = np.nonzero(check.near(line, check.CURVE_BAND_PX))
    assert set(rows) == {10} and (columns.min(), columns.max()) == (9, 40)


def test_shared_output_names_are_refused():
    with pytest.raises(check.CommandFailed, match='grid-18'):
        check.distinct([cases.case('grid:18'), {**cases.case('grid:19'), 'id': 'grid-18'}])


def test_a_curve_stroke_with_a_handle_on_its_end_has_an_outline():
    d = copy.deepcopy(cases.case('curve-stroke:3')['draws'][0])
    c = d['contours'][0]
    c['segs'][0][:2] = c['p']
    cases.stroke_outline(d)
    c['segs'][0] = c['p'] * 3  # and one with no length at all
    cases.stroke_outline(d)


def test_bleed_is_judged_inside_the_union_as_pld_compare_does():
    ref = np.ones((cases.H, cases.W, 4))
    case = {'id': 'seam', 'family': 'abutting', 'judge': 'abutting', 'draws': []}
    none = (np.empty((0, 4, 2)), np.empty((0, 4, 2)))
    for row, bleed in ((0, 0), (1, 4)):
        cand = ref.copy()
        cand[row, 100, :3] = 251 / 255
        assert check.judge(case, ref, ref[..., 0], cand, none)['checks']['bleed']['value'] == bleed


def test_a_hole_inside_a_stroked_curve_fails():
    """Its reference has straight edges all through the inside, which excuse nothing there."""
    d = cases.draw([{'p': [100, 100], 'segs': [[200, 60, 300, 140, 400, 100]], 'closed': False}],
                   stroke={'width': 40, 'cap': 'butt', 'join': 'miter', 'miter': 4})
    edges = check.outline(check.own_pdl(d))
    cov = np.zeros((cases.H, cases.W))
    cov[84:116, 110:390] = 1
    ref = np.repeat(cov[..., None], 4, axis=2)
    lines = check.near(edges[1], check.CURVE_BAND_PX) & check.shrink(cov > 0)
    y, x = np.argwhere(lines)[0]
    cand = ref.copy()
    cand[y, x, :3] -= 4 / 255
    case = {'id': 'hole', 'family': 'curve-stroke', 'judge': 'coverage', 'draws': [d]}
    assert check.judge(case, ref, cov, ref, edges)['checks']['inside and outside']['pass']
    verdict = check.judge(case, ref, cov, cand, edges)['checks']['inside and outside']
    assert not verdict['pass'] and verdict['at'] == [x, y]


def test_a_little_outside_a_round_cap_passes_and_outside_a_butt_one_fails():
    """The exporter's outline of a round cap is chords, the renderer's is curves; a butt one is a line in both."""
    passes = {}
    for cap in ('round', 'butt'):
        d = cases.draw([{'p': [100, 100], 'segs': [[200, 100]], 'closed': False}],
                       stroke={'width': 40, 'cap': cap, 'join': 'miter', 'miter': 4})
        edges = np.zeros((0, 4, 2)), np.linspace((200, 80), (200, 120), 4)[None]
        cov = np.zeros((cases.H, cases.W))
        cov[80:120, 100:200] = 1
        ref = np.repeat(cov[..., None], 4, axis=2)
        cand = ref.copy()
        cand[100, 200, :3] = 3 / 255
        case = {'id': cap, 'family': 'stroked-scribble', 'judge': 'coverage-dense', 'draws': [d]}
        passes[cap] = check.judge(case, ref, cov, cand, edges)['checks']['inside and outside']['pass']
    assert passes == {'round': True, 'butt': False}
