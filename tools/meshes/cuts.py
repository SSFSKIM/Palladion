"""Where in each picture the thing is: cut/<name>.png, by the same cutter that the mesh models use.  python3 cuts.py pic/*.png"""
import shutil, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent / "gen"))
from comfy import ROOT, Comfy, Graph
(ROOT / "cut").mkdir(exist_ok=True)
with Comfy(card_gb=6) as comfy:
    for p in map(Path, sys.argv[1:]):
        shutil.copy(p, ROOT / "in" / p.name)
        g = Graph()
        m = g("RemoveBackground", image=g("LoadImage", image=p.name), resolution=1024, bg_removal_model=g("LoadBackgroundRemovalModel", bg_removal_name="birefnet.safetensors"))
        out = g("SaveImage", images=g("MaskToImage", mask=m), filename_prefix=f"cut/{p.stem}")
        shutil.copy(comfy.run(g)[out.node][0], ROOT / "cut" / f"{p.stem}.png")
        print(p.stem, flush=True)
