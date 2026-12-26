"""Pictures of surfaces and rooms by words, for the stage: name=WxH=words ... -> made/<name>.png; --bare takes the light out."""
import shutil, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "gen-things"))
from comfy import ROOT, Comfy
from pictures import klein
A = [a.split("=", 2) for a in sys.argv[1:]]
made = Path(__file__).parent / "made"; made.mkdir(exist_ok=True)
with Comfy(card_gb=8) as comfy:
    for n, size, words in A:
        w, h = map(int, size.split("x"))
        files = comfy.run(klein(words, w, h, [1], f"plain/{n}", []))
        shutil.copy(next(iter(files.values()))[0], made / f"{n}.png")
from apart import Apart
from PIL import Image
apart = Apart()
for n, _, _ in A:
    if n.startswith("wood"):
        f = made / f"{n}.png"; f.rename(made / f"{n}-photo.png")
        apart(Image.open(made / f"{n}-photo.png"))["albedo"].save(f)
