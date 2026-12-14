"""Each examples/SUPPORTED scene's wire as the examples are compiled (examples/<name>/scene.py run as a module from the
tree's root, its `scene` or `build()`, `_to_wire(None)`, measured by pld-measure), written to <out>/<label>_<name>.wire.
Run from the tree's root under its tools/env.
    python3 supported_wires.py <out dir> <label>"""
import hashlib
import runpy
import sys
from pathlib import Path

OUT, LABEL = Path(sys.argv[1]), sys.argv[2]
ROOT = Path.cwd()
from palladion.mobject import using_measure_provider  # noqa: E402
from palladion.tex.structure import TypesetToolProvider, typeset_tool  # noqa: E402

names = list(dict.fromkeys(line.split()[0] for line in (ROOT / "examples" / "SUPPORTED").read_text().splitlines()
                           if line.strip() and not line.startswith("#")))
exe = typeset_tool()
assert exe, "no pld-measure: set PALLADION_TYPESET_TOOL"
with using_measure_provider(TypesetToolProvider(exe)):
    for name in names:
        sys.argv = [str(ROOT / "examples" / name / "scene.py")]
        ns = runpy.run_path(str(Path("examples") / name / "scene.py"), run_name="supported_example")
        scene = ns["scene"] if "scene" in ns else ns["build"]()
        wire = scene._to_wire(None)
        (OUT / f"{LABEL}_{name}.wire").write_bytes(wire)
        print(f"{LABEL} {name}: {len(wire)} bytes, sha256 {hashlib.sha256(wire).hexdigest()}", flush=True)
