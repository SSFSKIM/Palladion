"""The relaxed modules' texts of a build, by the names that PALLADION_GPU_MSL_DIR looks for: final_msl.py SHADERS_BUILD_DIR OUT"""
import re, shutil, sys
from pathlib import Path
src, out = Path(sys.argv[1]), Path(sys.argv[2]); shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True)
for gen in sorted(src.rglob("*.gen.cpp")):
    text = gen.with_name(gen.name.replace(".gen.cpp", ".metal"))
    if "battery" in gen.parent.name or not text.exists() or "math_mode(relaxed)" not in (t := text.read_text()): continue
    ident = re.search(r'unpackedModule\("([^"]+)"', gen.read_text(errors="replace"))[1]
    (out / (ident.replace("::", ".").replace("/", "_") + ".metal")).write_text(t)
print(len(list(out.iterdir())), "texts")
