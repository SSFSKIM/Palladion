"""The face of a person from near, sharp, and its colour and relief without light, for `skin.py`: a card, beside `repaint.py` and `apart.py` of tools/things.

    python3 face_anew.py <out> <who.txt> <cut.png>...      `near_crop.py picture cut.png 1.5` makes the cuts; who.txt has lines `name|who it is`

The picture model draws the cut again in its place, sharp (the face has 300 to 500 pixels in the picture that the mesh was made from); PRISM takes the light out.
Writes <out>/<name>-<seed>.png, -albedo.png and -normal.png.
"""
import shutil
import sys
import time
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path.home() / "pbw/gen-things")]
from apart import Apart  # noqa: E402
from comfy import ROOT, Comfy  # noqa: E402
from PIL import Image  # noqa: E402
from repaint import redrawn  # noqa: E402

SAY = ("The first picture is a portrait of {who}, enlarged and therefore blurred. Make it sharp: the same portrait in the same style, with exactly the same position, outline, face, expression, size and framing: "
       "nothing moves, nothing is added; eyes, brows, nose, lips and hairline stay exactly where they are. The skin gets its real fine detail: fine pores, small unevenness of colour, fine lines; the brows are of single hairs, "
       "the lips have their fine grooves. Lips closed, no eyelash make-up. Flat, even, shadowless light from all sides, no shine on the skin.")
out, who, cuts = Path(sys.argv[1]), dict(x.split("|", 1) for x in Path(sys.argv[2]).read_text().splitlines() if "|" in x), [Path(x) for x in sys.argv[3:]]
out.mkdir(parents=True, exist_ok=True)
apart = Apart()
with Comfy(card_gb=4) as comfy:
    for f in cuts:
        for seed in (1, 2):
            if (out / f"{f.stem}-{seed}-normal.png").exists():
                continue
            t = time.time()
            shutil.copy(f, ROOT / "in" / f"{f.stem}-cut.png")
            g, saved = redrawn(SAY.format(who=who.get(f.stem, "a person")), f"{f.stem}-cut.png", [], None, seed, f"faces/{f.stem}-{seed}", 1024, 1024, cut=False)
            new = Image.open(comfy.run(g)[saved[0]][0]).convert("RGB")
            new.save(out / f"{f.stem}-{seed}.png")
            for what, im in apart(new, ("albedo", "normal"), 20, new.size).items():
                im.save(out / f"{f.stem}-{seed}-{what}.png")
            print(f.stem, seed, f"{time.time() - t:.0f} s", flush=True)
