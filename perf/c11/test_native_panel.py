"""A retime can move an old picture; a new key need not change the overlay."""
import json
import subprocess

import pytest

from perf.c11 import suite
from perf.c11.test_evidence import sha


def test_cpu_overlay_digests_bind_every_position_and_reject_3d():
    from perf.c11 import native_panel as panel
    tool = suite.BIN/"pld-picture-pairs"
    if not all(p.exists() for p in [*suite.TOOLS, tool]):
        pytest.skip("needs release CPU tools")
    for name in ("camera_pixels", "cube_shell"):
        shot, = suite.catalog([name])["shots"]
        with suite.private_build(shot) as (root, script, env):
            info, keys = suite._build(shot, script, root/"first", env)
            package = root/"first/scene.pldn"
            if name == "cube_shell":
                with pytest.raises(subprocess.CalledProcessError):
                    panel.pictures(package, env, keys)
                continue
            pictures = panel.pictures(package, env, keys)
            assert len(pictures) == info["positions"] and len(set(pictures)) > 1
            raw = subprocess.check_output([tool, package, "overlay"], env=env)
            status = [json.loads(r)[2] for r in raw.splitlines()]
            assert [s == "equal" for s in status[1:]] == [a == b for a, b in zip(pictures, pictures[1:])]


def test_shifted_tail_reuses_content_even_with_new_keys_and_a_shorter_edit():
    from perf.c11 import native_panel as panel
    before = dict(keys=list("aabbcd"), pictures=list("aabbcd"))
    after = dict(keys=list("axbcd"), pictures=list("aabcd"))
    result = panel.contrast(before, after)
    assert result["overlap"] == 5 and result["removed_tail"] == 1 and result["added_tail"] == 0
    assert result["keys"]["changed_ranges"] == [[1, 2], [3, 5]]
    assert result["pictures"]["changed_ranges"] == [[3, 5]]
    assert result["keys"]["novel_positions"] == result["keys"]["novel_distinct"] == 1
    assert result["pictures"]["novel_positions"] == 0
    assert result["key_only"] == 1
    reverse = panel.contrast(after, before)
    assert reverse["added_tail"] == 1 and reverse["pictures"]["novel_positions"] == 0
    with pytest.raises(ValueError, match="same key"):
        panel.contrast(before, dict(after, pictures=list("aabcf")))


def test_digest_join_rejects_wrong_position_key_or_unsupported_overlay():
    from perf.c11 import native_panel as panel
    keys = [sha(0), sha(1)]
    first = [0, keys[0], sha("first")]
    assert panel.join(keys, [first, [1, keys[1], sha("next")]]) == [sha("first"), sha("next")]
    for r in ([first], [first, [1, keys[0], sha("next")]], [first, [2, keys[1], sha("next")]],
              [first, [1, keys[1], "tier1"]]):
        with pytest.raises(ValueError):
            panel.join(keys, r)
