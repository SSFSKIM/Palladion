"""The same later steps for every maker's mesh, by study 17's tools (`tools/things` at b364474721, with a mend of the coat that keeps ears, its files beside this one): the colour drawn anew, the light taken out of it, a coat.

    python3 after.py paint rabbit-hi3d ...      the sheet of all sides, then the three sides that the shots see      4 to 6 minutes each, 10 GB of the card
    python3 after.py bare rabbit-hi3d ...       the light out of the pictures                                       2 to 3 minutes each, 12 GB
    python3 after.py eyes rabbit-hi3d ...       for what was painted earlier: the eyes from near by; `calm`: by the processor, eyes, relief and coat anew
    python3 after.py coat rabbit-hi3d ...       by the processor, half a minute

Reads glb/<name>.glb and pic/<subject>.png; writes made/<name>/. What is there stays."""
import json
import os
import shutil
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE / "gen")]
WORDS = {
    "rabbit": dict(called="a sitting wild brown rabbit", kind="animal", coat="whiskers"),
    "bear": dict(called="a standing brown bear with thick fur", kind="animal", coat="fur", parts=["the eyes", "the bare black nose and the claws"]),
    "strawberry": dict(called="one ripe red strawberry with a green leaf crown", kind="thing", parts=["the red fruit", "the green leaves and the stem"]),
    "statue": dict(called="an old white marble bust of a woman with waved hair, with a few dark specks and veins in the marble", kind="thing"),
    "crab": dict(called="a horseshoe crab with a smooth olive brown shell, a few white barnacles and a long tail spine", kind="thing"),
    "cacao": dict(called="a ripe orange cacao pod cut open, with beans in white pulp inside", kind="thing", parts=["the white wet pulp and the beans in it", "the orange rind"]),
    "diver": dict(called="a salvage diver in an old copper diving helmet with brass fittings and a canvas suit, his face behind the window", kind="thing", parts=["the copper and brass metal of the helmet and the collar", "the round window with the man's face"]),
    "astronaut": dict(called="a woman astronaut in a white space suit without its helmet", kind="thing", parts=["the skin of her face", "her dark hair"]),
}
SIDES = [(0, 8), (50, 8), (-50, 8)]
of = lambda n: WORDS[n.rsplit("-", 1)[0]]  # noqa: E731


def main():
    do, *names = sys.argv[1:]
    if do == "paint":
        from comfy import ROOT, Comfy
        from repaint import SHEET_OF, Painter, Thing
        told = lambda n: json.loads((HERE / "made" / n / "parts.json").read_text())  # noqa: E731
        asks = lambda n: of(n).get("parts", ["the eyes", "the bare inside of the ears"] if "coat" in of(n) else None)  # noqa: E731
        begun = lambda n: (HERE / "made" / n / "begun").exists()  # noqa: E731
        names = [n for n in names if not (HERE / "made" / n / "painted").exists()]
        with Comfy(card_gb=float(os.environ.get("CARD_GB", "8"))) as comfy:
            for n in names:  # each step keeps what it made, should the machine stop it
                t, w, folder = time.time(), of(n), HERE / "made" / n
                folder.mkdir(parents=True, exist_ok=True)
                shutil.copy(HERE / "pic" / f"{n.rsplit('-', 1)[0]}.png", ROOT / "in" / f"{n}-first.png")
                fur = "coat" in w
                p = Painter(comfy, n, w["called"], Thing(HERE / "glb" / f"{n}.glb", 40 if fur else 0), folder, 4096, 1024, 4.0 if fur else 1.0)
                if begun(n):
                    p.again(near=True)
                else:
                    p.sheet(SHEET_OF, f"{n}-first.png")
                    p.done()
                    (folder / "begun").touch()  # what the sheet laid down is whole on the disk
                for k, side in enumerate(SIDES):
                    if all(q["file"] != f"{k}.png" for q in p.pictures):
                        p.side(k, side)
                        p.noted()
                if asks(n) and not told(n):
                    p.parts(SHEET_OF, asks(n))
                if fur:
                    p.face(SHEET_OF)
                    (folder / "sighted").touch()
                p.noted()
                (folder / "painted").write_text(f"{time.time() - t:.0f} s")
                print(f"{n}: painted in {time.time() - t:.0f} s", flush=True)
    if do == "eyes":  # for what was painted before the eyes were looked for from near the head
        from comfy import Comfy
        from repaint import Painter, Thing
        names = [n for n in names if "coat" in of(n) and (HERE / "made" / n / "painted").exists() and not (HERE / "made" / n / "sighted").exists()]
        with Comfy(card_gb=float(os.environ.get("CARD_GB", "8"))) as comfy:
            for n in names:
                folder = HERE / "made" / n
                p = Painter(comfy, n, of(n)["called"], Thing(HERE / "glb" / f"{n}.glb", 40), folder, 4096, 1024, 4.0)
                p.again(near=True)
                p.parts(p.head(), ["the eyes"])
                p.noted()
                (folder / "sighted").touch()
    if do == "calm":  # by the processor: eyes as balls, the fine relief without studs, the coat anew
        import numpy as np
        from PIL import Image
        from coat import coat
        from repaint import eyes, relief
        for n in names:
            folder = HERE / "made" / n
            d = np.load(folder / "thing.npz")
            relief(np.asarray(Image.open(folder / "texture.png").convert("RGB")), d["points"], d["faces"], d["uv"]).save(folder / "relief.png")
            if "coat" in of(n):
                eyes(folder)
                coat(folder, beard=of(n)["coat"] == "whiskers")
            (folder / "calm").touch()
    if do == "look":  # the eyes' places alone, again
        from repaint import eyes
        for n in names:
            print(n), eyes(HERE / "made" / n)
    if do == "bare":
        from apart import Apart
        from repaint import bare
        apart = None
        for n in names:
            if not (HERE / "made" / n / "texture.png").exists():
                apart = apart or Apart()
                bare(HERE / "made" / n, apart)
    if do == "coat":
        from coat import coat
        for n in names:
            if "coat" in of(n) and not (HERE / "made" / n / "coat.npz").exists():
                coat(HERE / "made" / n, beard=of(n)["coat"] == "whiskers")


if __name__ == "__main__":
    main()
