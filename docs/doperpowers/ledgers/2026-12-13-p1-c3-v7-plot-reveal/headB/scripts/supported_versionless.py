"""The frame rule's wire check across a version step (C3 V7 head B): each examples/SUPPORTED scene's wire from the
head's SDK and from main's (supported_wires.py), compared raw and with schema_version's four bytes zeroed
(base_outcomes.versionless, as test_supported_bytes compares them). Run from the head's root inside tools/env:
    python3 supported_versionless.py <dir holding head_<name>.wire and main_<name>.wire>"""
import hashlib
import sys
from pathlib import Path

sys.path.insert(0, "python")
from palladion.ir import container, schema_fb as fb  # noqa: E402
from palladion.timeline.tests.base_outcomes import versionless  # noqa: E402

O = Path(sys.argv[1])
names = ["foundation_seams", "expr_surface", "vertex_form", "circle_area", "camera_pixels"]
bad = 0
for n in names:
    h, m = (O / f"head_{n}.wire").read_bytes(), (O / f"main_{n}.wire").read_bytes()
    vh = fb.ScenePackage.GetRootAs(container.read(h).ir, 0).SchemaVersion()
    vm = fb.ScenePackage.GetRootAs(container.read(m).ir, 0).SchemaVersion()
    diff = [i for i in range(min(len(h), len(m))) if h[i] != m[i]]
    eq = versionless(h) == versionless(m)
    bad += not eq
    print(f"{n}: schema {vh} vs {vm}; {len(h)} vs {len(m)} bytes; raw bytes differing {len(diff)} at {diff[:8]}; "
          f"versionless equal {eq}; versionless sha256 {hashlib.sha256(versionless(h)).hexdigest()[:16]}")
print("all versionless equal" if not bad else f"{bad} differ")
sys.exit(1 if bad else 0)
