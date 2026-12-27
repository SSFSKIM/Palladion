"""The same later steps for every maker's mesh, by study 17's tools (`tools/things` at cf9dbe94d9, its files beside this one): the colour drawn anew, the light taken out of it, a coat.

    python3 after.py paint rabbit-hi3d ...      the sheet of all sides, then the three sides that the shots see      4 to 6 minutes each, 10 GB of the card
    python3 after.py bare rabbit-hi3d ...       the light out of the pictures                                       2 to 3 minutes each, 12 GB
    python3 after.py coat rabbit-hi3d ...       by the processor, half a minute

Reads glb/<name>.glb and pic/<subject>.png; writes made/<name>/. What is there stays."""
import json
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
        names = [n for n in names if not (HERE / "made" / n / "pictures.json").exists()]
        with Comfy(card_gb=8) as comfy:
            for n in names:
                t, w, folder = time.time(), of(n), HERE / "made" / n
                folder.mkdir(parents=True, exist_ok=True)
                shutil.copy(HERE / "pic" / f"{n.rsplit('-', 1)[0]}.png", ROOT / "in" / f"{n}-first.png")
                fur = "coat" in w
                p = Painter(comfy, n, w["called"], Thing(HERE / "glb" / f"{n}.glb", 40 if fur else 0), folder, 4096, 1024, 4.0 if fur else 1.0)
                p.sheet(SHEET_OF, f"{n}-first.png")
                for k, side in enumerate(SIDES):
                    p.side(k, side)
                if parts := w.get("parts", ["the eyes", "the bare inside of the ears"] if fur else None):
                    p.parts(SHEET_OF, parts)
                if fur:
                    p.nose(SHEET_OF)
                p.done()
                print(f"{n}: painted in {time.time() - t:.0f} s", flush=True)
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
