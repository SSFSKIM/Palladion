"""Private f51 modules. Keep device coordinates absolute up to the list write."""
from pathlib import Path
import runpy
import sys

from hashlib import sha1


def generate(root, out):
    if out.name != "orbit_window_kernels":
        raise ValueError(out)
    bind = root / "view3d/bind.py"
    data = bind.read_bytes()
    if sha1(f"blob {len(data)}\0".encode()+data).hexdigest() != "f9616e53dd3e0f337ee8d1c7b4f46a51a109cec5":
        raise ValueError("expected e4960e866 bindings")
    api = runpy.run_path(str(bind))
    api["generate"](root / "tier1", out)

    def patch(name, *edits):
        path = out / (name + ".slang")
        s = path.read_text()
        for n, a, b in edits:
            if s.count(a) != n:
                raise ValueError((name, a))
            s = s.replace(a, b)
        path.write_text(s)

    # Keep step.size.xy (projection) and band.y (lighting). Write a
    # compact cell index to the list, not to depthAt or buildMask.
    step = "gScene.step[0]."
    patch("tier1_abuf",
          (1, "uint m) {\n#ifdef VIEW_REQUESTED_LINKS", """uint m) {
    uint2 localXY = uint2(p) - gScene.step[0].band.zw;
    if (localXY.x >= gScene.step[0].size.w || localXY.y >= gScene.step[0].band.x) return;
#ifdef VIEW_REQUESTED_LINKS"""),
          (2, "uint(p.y) * gScene.step[0].size.x + uint(p.x)",
           "localXY.y * gScene.step[0].size.w + localXY.x"),
          (2, "gScene.step[0].size.x * gScene.step[0].size.y",
           "gScene.step[0].size.w * gScene.step[0].band.x"))
    # p stays local for head, count, ticket, output and entity stores.
    patch("shallow", (1, step+"size.y", step+"band.x"), (1, step+"size.x", step+"size.w"))
    patch("tail", (1, step+"size.x", step+"size.w"))
    # Only these three loads address the full-size opaque attachments.
    # This include serves the inline stack and every indirect tail bucket.
    patch("resolve_store", *[
        (1, "loadMS(gRes.opaque"+plane+", p,",
         "loadMS(gRes.opaque"+plane+", p + int2(gScene.step[0].band.zw),")
        for plane in ("Draw", "Color", "Depth")
    ])


if __name__ == "__main__":
    generate(*map(Path, sys.argv[1:]))
