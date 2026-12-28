"""An animal, a plant, food or a stone, from an author's words to a thing that a scene can hold, by one command on a machine with a card:

    python3 things.py things.toml [name ...]        writes made/<name>/ ; what is there already stays, `--again` makes it anew

    [hare]
    is = "a young brown hare sitting upright"       what it is
    looks = "with long black-tipped ears"           more of what is to be seen, if you like
    coat = "fur"                                    or "whiskered fur", "scales"; without it the skin is bare
    kind = "animal"                                 or "thing"
    gloss = "waxy"                                  or "polished", "wet", "satin"; without it dull
    form = "box 1 1 1 .05"                          a body that everybody knows is built, not guessed: width, depth, height, how round its edges are
    iris = "#b98a3a"                                its eyes' colour; without it the photograph's
    pupil = "slit"                                  a cat's, a gecko's; without it round
    metal = true                                    it shines by what it mirrors: give the scene something bright beside it
    metal = "#cbb684"                               the same, of this colour: a metal's stands in tables, and a photograph's is that of its lamps
    parts = ["the red fruit", "the green leaves"]   what of it shines or lets light through in its own way, two at most
    seed = 1                                        another one of the same words
    mesh = "bought/hare.glb"                        a mesh from elsewhere, its front towards +z, 200,000 triangles at most, with
    picture = "bought/hare.png"                     the picture that it was made from: for a face, a bought one is better than ours. Without a coat it
                                                    keeps the colours, gloss and relief that it came with, which are finer than those painted anew

In the scene: `from made import thing`, then `thing("made/hare", height=.5)`.
Its steps: a picture (seconds), a mesh from it (two minutes), the mesh painted anew all round (five), the light taken out of the paint (four), the coat (half).
"""
import argparse
import contextlib
import json
import shutil
import sys
import time
import tomllib
from pathlib import Path

HERE = Path(__file__).resolve().parent
SIZE = 2048  # of the picture on the skin: a texel is then a nine-hundredth of the thing's height, as fine as the painted pictures are
sys.path[:0] = [str(HERE), str(HERE.parent / "gen-things")]
STYLE = {"animal": "Realistic wildlife photograph with fine detail of fur and feather.", "thing": "Realistic colour photograph of a natural subject with fine detail of its surface."}
WHOLE = "is in the picture, centred, with empty space around it. Plain, empty, light grey studio background. Soft, even, shadowless light from all sides, no cast shadow, no rim light, no reflections. Sharp everywhere."


def said(words):
    return f"{STYLE[words['kind']]} {words['is'][:1].upper()}{words['is'][1:]}{', ' + words['looks'] if 'looks' in words else ''}. The whole {'animal' if words['kind'] == 'animal' else 'object'} {WHOLE}"


def shaped(comfy, name, words, again):
    """Its picture and its mesh: tmp/th/<name>.png, glb/<name>.glb."""
    from meshes import shaped as mesh
    from pictures import klein
    from repaint import ROOT
    first, glb = ROOT / f"tmp/th/{name}.png", HERE / "glb" / f"{name}.glb"
    first.parent.mkdir(parents=True, exist_ok=True), glb.parent.mkdir(exist_ok=True)
    seed = words.get("seed", 1)
    if "form" in words and (again or not glb.exists()):
        from glbs import exact
        exact(glb, words["form"])
    if "mesh" in words:
        first.exists() or shutil.copy(HERE / words["picture"], first), glb.exists() or shutil.copy(HERE / words["mesh"], glb)
        return
    if again or not first.exists():
        shutil.copy(files_of(comfy.run(klein(said(words), 1280, 1024, [seed], f"pictures/{name}")))[-1], first)
    if again or not glb.exists():
        shutil.copy(first, ROOT / "in" / f"{name}.png")
        files = files_of(comfy.run(mesh(f"{name}.png", "pixal3d", seed, 1024, 200_000, SIZE, f"th-{name}", 768, 34)))
        shutil.copy(next(f for f in files if "-dense" not in f), glb)


def files_of(out):
    return [str(f) for v in out.values() for f in v] if isinstance(out, dict) else [str(f) for f in out]


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("words", type=Path), a.add_argument("names", nargs="*"), a.add_argument("--again", action="store_true"), a.add_argument("--shape", action="store_true", help="only its picture and its mesh"), a.add_argument("--card-gb", type=float, default=14)
    a = a.parse_args()
    who = {k: {"kind": "thing"} | v for k, v in tomllib.loads(a.words.read_text()).items() if "is" in v}
    names = a.names or list(who)
    from repaint import OF_KIND, SHEET_BUILT, SHEET_OF, SIDES_BUILT, SIDES_OF, Painter, Thing, bare, eyes
    made = lambda n: HERE / "made" / n  # noqa: E731
    asked = lambda n: who[n].get("parts", OF_KIND.get(who[n]["kind"], []) + ["the bare inside of the ears"] * ("fur" in who[n].get("coat", "")))  # noqa: E731
    painted = lambda n: not a.again and (made(n) / "pictures.json").exists()  # noqa: E731
    own = lambda n: "mesh" in who[n] and "coat" not in who[n]  # noqa: E731
    round_ = lambda n: (SHEET_BUILT, SIDES_BUILT) if "form" in who[n] else (SHEET_OF, SIDES_OF)  # noqa: E731
    sides = lambda n: len(round_(n)[1]) if own(n) else len(json.loads((made(n) / "pictures.json").read_text()))  # noqa: E731
    todo = [n for n in names if not painted(n) or sides(n) < len(round_(n)[1]) or (asked(n) and (made(n) / "parts.json").read_text() == "{}")]  # each step keeps what it made, should the machine stop it
    import comfy as C
    with C.Comfy(card_gb=a.card_gb) if todo else contextlib.nullcontext() as card:
        for n in todo:
            t, w, folder = time.time(), who[n], made(n)
            shaped(card, n, w, a.again)
            print(f"{n} {time.time() - t:4.0f} s  picture and mesh", flush=True)
            if a.shape:
                continue
            folder.mkdir(parents=True, exist_ok=True)
            shutil.copy(C.ROOT / f"tmp/th/{n}.png", C.ROOT / "in" / f"{n}-first.png")
            fur = "fur" in w.get("coat", "")
            p = Painter(card, n, w["is"], Thing(HERE / "glb" / f"{n}.glb", 40 if fur else 0, w.get("gloss"), w["kind"] != "animal", "form" in w), folder, SIZE, 1024, 4.0 if fur else 1.0, bool(w.get("metal")))
            if own(n):
                p.kept()
            elif painted(n):
                p.again(near=True)
            else:
                p.sheet(round_(n)[0], f"{n}-first.png")
                p.done()
            for k, side in enumerate(() if own(n) else round_(n)[1]):
                if all(q["file"] != f"{k}.png" for q in p.pictures):
                    p.side(k, side)
                    p.noted()
            if parts := asked(n):
                p.parts(SHEET_OF, parts)
            if w["kind"] == "animal":
                p.face(SHEET_OF)
            p.done()
    for n in names if not a.shape else ():
        folder, w = made(n), who[n]
        (folder / "words.json").write_text(json.dumps(w))
        if own(n):
            eyes(folder)
        elif n in todo or not (folder / "texture.png").exists() or not list(folder.glob("*-skin.png")):
            from apart import Apart
            bare(folder, Apart, SIZE)
        if "coat" in w and (n in todo or not (folder / "coat.npz").exists()):
            import coat
            coat.coat(folder, beard="whisker" in w["coat"], leaf="scale" in w["coat"])


if __name__ == "__main__":
    main()
