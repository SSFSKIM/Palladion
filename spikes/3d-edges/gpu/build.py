"""Compiles the bench's shaders with the install's slangc: build.py OUTDIR (inside tools/env)."""
import os, subprocess, sys
from pathlib import Path
here, out = Path(__file__).parent, Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
text = (here/"../../../cpp/render/coverage2d/include/palladion/render/coverage2d/sample_layout.h").read_text()
X, Y = ([int(v) for v in text.split(f"{n}[64] = {{")[1].split("}")[0].split(",")] for n in ("kG2SampleX", "kG2SampleY"))
four = [(48, 16), (112, 48), (16, 80), (80, 112)]
near = [0]*4
for k, p in enumerate(zip(X, Y)): near[min(range(4), key=lambda s: (p[0]-four[s][0])**2 + (p[1]-four[s][1])**2)] |= 1 << k
nearest = [f"-DNEAREST{i}=uint2({m & 0xffffffff}u,{m >> 32}u)" for i, m in enumerate(near)]
def make(name, source, entry, stage, *flags):
    done = subprocess.run(["slangc", here/source, "-target", "spirv", "-profile", "spirv_1_6", "-entry", entry, "-stage", stage, "-fvk-use-scalar-layout",
                    "-matrix-layout-column-major", "-O3", "-o", out/f"{name}.spv", *flags, *([f"-DDEBUG_AT={os.environ['DEBUG_AT']}"] if "DEBUG_AT" in os.environ else [])], capture_output=True, text=True)
    if done.returncode:
        text = done.stderr.splitlines()
        sys.exit(f"{name}:\n" + "\n".join(l for i, l in enumerate(text) if any("error" in k for k in text[max(0, i-5):i+1])))
make("vs", "ids.slang", "vsId", "vertex"), make("fs", "ids.slang", "fsId", "fragment")
for n in (4, 8, 16): make(f"find{n}", "find.slang", "csFind", "compute", f"-DSAMPLES={n}")
make("open", "open.slang", "csOpen", "compute"), make("shade", "shade.slang", "csShade", "compute")
make("name", "name.slang", "csName", "compute"), make("namer", "name.slang", "csName", "compute", "-DRING"), make("args", "name.slang", "csArgs", "compute")
make("setup", "setup.slang", "csSetup", "compute"), make("areas", "areas.slang", "csAreas", "compute", *nearest), make("areast", "areas.slang", "csAreas", "compute", *nearest, "-DTABLE"), make("dense", "areas.slang", "csDense", "compute", *nearest)
make("find1", "find1.slang", "csFind1", "compute"), make("openl", "open.slang", "csOpen", "compute", "-DLEAN")
make("namel", "name.slang", "csName", "compute", "-DLEAN"), make("namerl", "name.slang", "csName", "compute", "-DRING", "-DLEAN")
make("name3l", "name.slang", "csName", "compute", "-DRING", "-DLEAN", "-DSTEPS=3")
make("areasl", "areas.slang", "csAreas", "compute", *nearest, "-DTABLE", "-DLEAN")
make("setups", "setup.slang", "csSetup", "compute", "-DSWIFT"), make("denses", "areas.slang", "csDense", "compute", *nearest, "-DSWIFT")
make("swift", "swift.slang", "csSwift", "compute", "-DKEY=.97"), make("fill", "swift.slang", "csFill", "compute", "-DKEY=1"), make("args2", "swift.slang", "csArgs2", "compute", "-DKEY=1")
make("names", "name.slang", "csName", "compute", "-DLEAN", "-DHASH=512"), make("name3s", "name.slang", "csName", "compute", "-DRING", "-DLEAN", "-DSTEPS=3", "-DHASH=512")
make("find1q", "find1.slang", "csFind1", "compute", "-DQUICK"), make("spread", "spread.slang", "csSpread", "compute")
for steps, name in ((0, "name0q"), (1, "nameq")): make(name, "name.slang", "csName", "compute", "-DLEAN", "-DQUICK", "-DHASH=512", f"-DSTEPS={steps}")
make("name3q", "name.slang", "csName", "compute", "-DRING", "-DLEAN", "-DQUICK", "-DSTEPS=3")
make("spreadd", "spread.slang", "csSpread", "compute", "-DDIFFER")
make("swift4", "swift.slang", "csSwift", "compute", "-DKEY=.97", "-DSLOTS=4"), make("swift3", "swift.slang", "csSwift", "compute", "-DKEY=.97", "-DSLOTS=3")
make("namef", "name.slang", "csName", "compute", "-DRING", "-DLEAN", "-DQUICK", "-DHASH=256", "-DLATER"), make("namem", "name.slang", "csName", "compute", "-DRING", "-DLEAN", "-DQUICK", "-DSTEPS=3", "-DMORE")
make("crowd", "areas.slang", "csCrowd", "compute", *nearest, "-DSWIFT")
for most in (6, 10, 16): make(f"swiftm{most}", "swift.slang", "csSwift", "compute", "-DKEY=.97", "-DSLOTS=4", f"-DMOST={most}")
make("swiftm6s3", "swift.slang", "csSwift", "compute", "-DKEY=.97", "-DSLOTS=3", "-DMOST=6")
make("nameff", "name.slang", "csName", "compute", "-DRING", "-DLEAN", "-DQUICK", "-DHASH=256", "-DLATER", "-DFUSE"), make("namemf", "name.slang", "csName", "compute", "-DRING", "-DLEAN", "-DQUICK", "-DSTEPS=3", "-DMORE", "-DFUSE")
make("crowdb", "areas.slang", "csCrowd", "compute", *nearest, "-DSWIFT", "-DBEHIND")
for most, slots in ((4, 3), (6, 3), (8, 3)): make(f"first{most}", "swift.slang", "csSwift", "compute", "-DKEY=.97", f"-DSLOTS={slots}", f"-DMOST={most}", "-DLEVEL=1")
for most in (16, 24): make(f"second{most}", "swift.slang", "csSwift", "compute", "-DKEY=.97", "-DSLOTS=5", f"-DMOST={most}", "-DLEVEL=2")
for c in (4, 8, 16, 32): make(f"shade{c}", "shade.slang", "csShade", "compute", f"-DCONTRAST={c}")
make("again", "shade.slang", "csAgain", "compute", "-DAGAIN"), make("areasa", "swift.slang", "csSwift", "compute", "-DKEY=.97", "-DSLOTS=5", "-DMOST=16", "-DAFTER")
make("areasf", "swift.slang", "csSwift", "compute", "-DKEY=.97", "-DSLOTS=5", "-DMOST=16", "-DAFTER", "-DLEAVE")
make("namea", "name.slang", "csName", "compute", "-DRING", "-DLEAN", "-DQUICK", "-DSTEPS=3", "-DFUSE", "-DAFTER")
make("shown", "shade.slang", "csShade", "compute", "-DSHOWN")
for c in (4, 8, 16, 32): make(f"apart{c}", "apart.slang", "csApart", "compute", f"-DCONTRAST={c}"), make(f"near{c}", "apart.slang", "csNear", "compute", f"-DCONTRAST={c}")
