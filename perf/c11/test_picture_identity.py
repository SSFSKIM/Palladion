"""Source returns, reordered poses and decoded holds need exact sample checks."""
import hashlib
import subprocess

import pytest

from perf.c11 import suite


def test_equal_scores_do_not_imply_equal_reconstructions():
    from perf.c11.picture_identity import changes

    def pair(source, decoded):
        return [[hashlib.sha256(s.encode()).hexdigest(), hashlib.sha256(d.encode()).hexdigest()]
                for s, d in zip(source, decoded, strict=True)]

    before = pair("aabcdd", "112344")
    after = pair("aabbdd", "312245")
    result = changes(before, after)
    assert result == {"positions": 6, "source_changed": [[3, 4]], "decoded_changed": [[0, 1], [3, 4], [5, 6]],
                      "same_source_different_decode": [[0, 1], [5, 6]], "new_sources": 0, "new_decodes": 1}
    for bad in (after[:-1], after + after[:1], after[:-1]+[["",""]]):
        with pytest.raises(ValueError):
            changes(before, bad)


def test_record_the_actual_hevc_picture_type_not_the_keyframe_flag():
    from perf.c11.cue_reconstruction import vcl_type

    def nal(kind):
        return bytes([0, 0, 0, 3]) + bytes([kind << 1, 1, 0x80])
    assert vcl_type(nal(39) + nal(20)) == 20
    assert vcl_type(nal(21)) == 21
    assert vcl_type(nal(1)) == 1
    for malformed in (nal(39), nal(19)[:-1], nal(19) + bytes(1), nal(19) + nal(1)):
        with pytest.raises(ValueError):
            vcl_type(malformed)


def test_cpu_rgb24_is_tight_and_retains_color_on_black():
    tool = suite.BIN/"pld-picture-pairs"
    if not all(p.exists() for p in [*suite.TOOLS, tool]):
        pytest.skip("release picture probe")
    shot, = suite.catalog(["camera_pixels"])["shots"]
    with suite.private_build(shot) as (root, script, env):
        script.write_text("""import palladion as P
s = P.Scene(fps=30)
s.add(P.Square(side_length=1, stroke_width=0, fill_color="#c33218", fill_opacity=1))
s.timeline = P.Wait(1/30)
P.run(s)
""")
        suite._build(dict(shot, frames=1), script, root/"out", env)
        raw = subprocess.check_output([tool, root/"out/scene.pldn", "rgb24"], env=env)
        assert len(raw) == 3*1920*1080 and raw[:3] == bytes(3)
        i = 3*(540*1920+960)
        assert raw[i:i+3] == bytes.fromhex("c33218")
