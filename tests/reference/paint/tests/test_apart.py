"""The exact renderer shares nothing with the engine's: what its sources include, directly or through a header of its
own, names none of the engine's directories. (pld_eval links cpp/curve; none of its headers is included here.)"""

import re
from pathlib import Path

HERE = Path(__file__).resolve().parents[2]
PARTS = [d for d in (HERE / "paint", HERE / "scene") if d.is_dir()]
ENGINE = re.compile(r'#include\s+[<"](?:.*/)?(?:palladion/)?(curve|scene_loop|render|rhi|gpu|tier0|tier1|frame|scene)/')
OWN = re.compile(r'#include\s+[<"]palladion/(\w+)/')


def test_no_header_of_the_engines_renderer():
    files = [f for d in PARTS for f in d.rglob("*") if f.suffix in (".h", ".cpp")]
    assert len(files) > 10
    for f in files:
        # But for a header beside it in these two directories.
        text = "\n".join(t for t in f.read_text().splitlines()
                         if not ((m := re.match(r'#include "(.*)"', t)) and any((f.parent / m[1]).resolve().is_relative_to(d) for d in PARTS)))
        assert not ENGINE.search(text), f"{f} includes {ENGINE.search(text).group(0)}"
        others = set(OWN.findall(text)) - {"reference", "eval", "ir", "schema"}
        assert not others, f"{f} includes palladion/{others}"
