"""The tile variant shades at pixel rate only while nothing a per-sample fragment computes is a call
(shaders/tier1/tier1_tile.slang, "Inlining"). Checks, for every fragment function of tile_mtl.mm that
reads its sample id:

1. it is `flatten`, and every function of the Slang module it calls is a leaf of the emitted MSL
   (calls no other function of the module): Slang's [ForceInline] did its part;
2. where the Metal toolchain is installed (`xcrun metal`), its AIR, compiled with the pass's options,
   calls no function of the module: the Metal compiler did its part. Without the toolchain this step
   says so and is not run.

    tile_pixel_rate.py <tile_mtl.mm> <tier1_tile.metal, Slang's output> <scratch dir>
"""

import re
import shutil
import subprocess
import sys
from pathlib import Path


def bodies(text):
    """Function name -> body, for every function defined at the top level of an MSL text."""
    out = {}
    for m in re.finditer(r"^[^\s/#}][^;{}]*?\{", text, re.M):
        head = re.sub(r"__attribute__\(\(\w+\)\)|\[\[\w+\]\]", "", m.group(0))
        name = re.search(r"(\w+)\(", head)
        depth, i = 1, m.end()
        while depth:
            depth += {"{": 1, "}": -1}.get(text[i], 0)
            i += 1
        if name and "=" not in head and not head.lstrip().startswith(("struct", "constant", "static constant")):
            out[name.group(1)] = (m.group(0), text[m.end():i])
    return out


def main():
    mm, slang_msl, scratch = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    kmsl = re.search(r'const char\* kMsl = R"msl\((.*?)\)msl";', mm.read_text(), re.S).group(1)
    module = slang_msl.read_text()
    slang_fns, ours = bodies(module), bodies(kmsl)
    entries = {n: b for n, b in ours.items() if "[[fragment]]" in b[0] and "[[sample_id]]" in b[0]}
    errors = []
    if not entries:
        errors.append("no per-sample fragment function found in tile_mtl.mm's MSL")

    def reach(body, seen):  # module functions a body calls, through tile_mtl.mm's own helpers
        for c in re.findall(r"\b(\w+)\(", body):
            if c in slang_fns:
                seen.add(c)
            elif c in ours and c not in seen and c not in entries:
                seen.add(c)
                reach(ours[c][1], seen)
        return seen

    for name, (head, body) in sorted(entries.items()):
        if "__attribute__((flatten))" not in head:
            errors.append(f"{name}: not __attribute__((flatten))")
        for f in sorted(c for c in reach(body, set()) if c in slang_fns):
            inner = sorted({c for c in re.findall(r"\b(\w+)\(", slang_fns[f][1]) if c in slang_fns and c != f})
            if inner:
                errors.append(f"{name} -> {f}: calls {', '.join(inner)} in Slang's output (not [ForceInline])")

    metal = shutil.which("xcrun") and subprocess.run(["xcrun", "metal", "--version"], capture_output=True).returncode == 0
    if metal:
        scratch.mkdir(parents=True, exist_ok=True)
        src, ll = scratch / "tile.metal", scratch / "tile.ll"
        src.write_text(module + kmsl)
        # tile_mtl.mm compiles with MTLMathModeSafe and preserveInvariance.
        subprocess.run(["xcrun", "metal", "-std=metal4.0", "-fmetal-math-mode=safe", "-fpreserve-invariance", "-S",
                        "-emit-llvm", "-o", str(ll), str(src)], check=True)
        air = ll.read_text()
        for name in sorted(entries):
            m = re.search(r"^define [^\n]*@" + name + r"\(.*?^}", air, re.S | re.M)
            if not m:
                errors.append(f"{name}: not in the AIR")
                continue
            calls = sorted({c for c in re.findall(r"call [^@\n]*@([\w.$]+)\(", m.group(0)) if not c.startswith(("air.", "llvm."))})
            if calls:
                errors.append(f"{name}: its AIR calls {', '.join(calls)}")
            else:
                print(f"{name}: AIR calls no function of the module")
    else:
        print("AIR step not run: no Metal toolchain (xcodebuild -downloadComponent MetalToolchain)")
    for e in errors:
        print("FAIL:", e)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
