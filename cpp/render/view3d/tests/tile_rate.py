"""What a layer's fragment computes runs once a pixel only while it calls nothing (shaders/view3d/tile_draw.slang): in the code
that Metal's compiler makes of the module, the fragments that read their sample call no function but the one that takes a node,
which is a sample's own.

    tile_rate.py <view_tile_draw.metal>, and any other"""
import re
import subprocess
import sys

wrong = []
for module in sys.argv[1:]:
    got = subprocess.run(["xcrun", "-sdk", "macosx", "metal", "-std=metal4.0", "-S", "-emit-llvm", module, "-o", "-"],
                         capture_output=True, text=True)
    if got.returncode:
        sys.exit("the module does not compile, or there is no Metal toolchain:\n" + got.stderr)
    for name in ("fsTileLayer", "fsTileCard"):
        body = re.search(rf"^define [^\n]*@{name}\(.*?^}}", got.stdout, re.M | re.S)
        if not body:
            wrong.append(f"{module}: no {name}")
            continue
        calls = {c for c in re.findall(r"call [^\n]*?@([\w.]+)\(", body[0]) if not c.startswith(("air.", "llvm."))}
        wrong += [f"{module}: {name} calls {c}" for c in sorted(calls) if "bumpTakeGuarded" not in c]
if wrong:
    sys.exit("\n".join(wrong))
