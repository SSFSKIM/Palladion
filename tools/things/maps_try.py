"""Does the picture model draw maps by words? name=sheet.png ..."""
import shutil, sys, time
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "gen-things"))
from comfy import ROOT, Comfy
from repaint import redrawn
from PIL import Image
SAY = {
    "hair": "Turn this sheet of photographs into a sheet of grey masks, in exactly the same places and outlines. Paint in plain white every part that has long fur, hair or down, in mid grey every part with short fur, and in plain black everything bare: eyes, nose, claws, inner ears, bare skin, and the background. Flat greys, no shading, no texture, no lines.",
    "wet": "Turn this sheet of photographs into a sheet of grey masks, in exactly the same places and outlines. Paint in plain white every part that is wet or shines like glass or lacquer, such as eyes, in mid grey what has a satin shine, such as a waxy leaf, and in black everything dull and dry, and the background. Flat greys, no shading, no texture, no lines.",
    "thin": "Turn this sheet of photographs into a sheet of grey masks, in exactly the same places and outlines. Paint in plain white every part so thin or so clear that light would shine through it, such as a petal, a thin leaf or an ear, in mid grey soft juicy flesh, and in black everything thick and solid, and the background. Flat greys, no shading, no texture, no lines.",
    "parts": "Turn this sheet of photographs into a flat colour map of its parts, in exactly the same places and outlines: each kind of surface has one plain colour, fur red, eyes white, nose yellow, claws blue, inner ear green, background black. No shading, no texture, no lines.",
}
with Comfy(card_gb=4) as comfy:
    for a in sys.argv[1:]:
        n, f = a.split("=")
        im = Image.open(f).convert("RGB"); im = im.resize((im.width // 16 * 16, im.height // 16 * 16)); im.save(ROOT / "in" / f"{n}-map.png")
        for k, text in SAY.items():
            if k == "parts" and "rabbit" not in n: continue
            t = time.time()
            g, saved = redrawn(text, f"{n}-map.png", [], None, 1, f"maps/{n}-{k}", *im.size, cut=False)
            out = Path(__file__).parent / "maps"; out.mkdir(exist_ok=True)
            shutil.copy(comfy.run(g)[saved[0]][0], out / f"{n}-{k}.png")
            print(n, k, round(time.time() - t, 1), flush=True)
