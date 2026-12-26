"""A generated mesh painted anew by the picture model, sharp and without light, from all round and then from the shot's own cameras.

    python3 repaint.py subjects.toml name ... [--sides 0:8,55:8,...] [--shots shots.json] [--size 4096]     with a card, under l4-run

1. *A sheet:* all sides of the mesh on one picture, redrawn as a whole: so the thing has one look, and no face behind.
2. *Side after side,* each shown with what is painted already, only the rest open, and its own place on the sheet as the model for it.
   A picture whose outline is not the mesh's is drawn again with another seed; the best of them is taken.
3. *Light taken out* of each picture (`apart.py`); what is laid on the mesh is colour alone, the photograph goes on beside it for the next side.
4. *Shots:* the same as 2 and 3 from places near by, where the film looks.
Reads glb/<name>.glb here and tmp/th/<name>.png, its first picture; writes made/<name>/: texture.png (colour), sure.png, sheet.png, sides, check.png.
"""
import argparse
import io
import json
import shutil
import sys
import time
import tomllib
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / "gen-things")]
import onto  # noqa: E402
from comfy import ROOT, Comfy, Graph  # noqa: E402
from glbs import normals_of, read, smoothed  # noqa: E402

EVEN = "Flat, even, shadowless light from all sides, plain light grey background, no cast shadow on the ground, sharp everywhere."
HOLD = "exactly the same position, outline, pose, size and framing: nothing moves, nothing is added"
SHEET = (
    "The first picture is a sheet with {n} views of one computer model of {what}, turned a little from view to view. Make each view a real photograph of the same single subject, in exactly the same place "
    "on the sheet, with " + HOLD + ". The surface gets its real fine detail as in the second picture, of the same fineness and colours in all views. A view that shows no face in the model shows none in the photograph. " + EVEN + " No text, no lines."
)
SIDE = (
    "The first picture shows {what}{place}; a part of it is a real photograph and the rest is a blurred computer model. Make all of it one real photograph with " + HOLD + ". The sharp part stays as it is; the blurred part gets the "
    "real fine detail, colours and pattern of the sharp part beside it, just as fine. {model}" + EVEN
)
MODEL = "The second picture shows the same subject from about the same side: take its look from there and not its position. "
NEAR = (
    "The first picture is a close view of a part of {what}, not quite sharp. Make it a real macro photograph of the same part with " + HOLD + ", with the finest real detail of its surface, as sharp as a very good lens shows it. "
    "The colours and the pattern stay. " + EVEN
)


def redrawn(text, view, models, mask, seed, prefix, wide, high, cut=True):
    """The graph. `mask`: a picture in ComfyUI's input folder, white where it may paint; `cut`: also what of the new picture is the thing."""
    g = Graph()
    unet = g("UNETLoader", unet_name="flux-2-klein-4b-fp8.safetensors", weight_dtype="default")
    clip = g("CLIPLoader", clip_name="qwen_3_4b_fp8_mixed.safetensors", type="flux2", device="default")
    vae = g("VAELoader", vae_name="flux2-vae.safetensors")
    yes = g("CLIPTextEncode", text=text, clip=clip)
    no = g("ConditioningZeroOut", conditioning=yes)
    first = None
    for name in (view, *models):
        latent = g("VAEEncode", pixels=g("LoadImage", image=name), vae=vae)
        first = first or latent
        yes, no = (g("ReferenceLatent", conditioning=c, latent=latent) for c in (yes, no))
    start = g("EmptyFlux2LatentImage", width=wide, height=high, batch_size=1)
    if mask:
        start = g("SetLatentNoiseMask", samples=first, mask=g("LoadImageMask", image=mask, channel="red"))
    out = g("SamplerCustomAdvanced", noise=g("RandomNoise", noise_seed=seed), guider=g("CFGGuider", model=unet, positive=yes, negative=no, cfg=1.0),
            sampler=g("KSamplerSelect", sampler_name="euler"), sigmas=g("Flux2Scheduler", steps=4, width=wide, height=high), latent_image=start)  # fmt: skip
    image = g("VAEDecode", samples=out, vae=vae)
    saved = [g("SaveImage", images=image, filename_prefix=prefix).node]
    if cut:
        seen = g("RemoveBackground", image=image, resolution=1024, bg_removal_model=g("LoadBackgroundRemovalModel", bg_removal_name="birefnet.safetensors"))
        saved.append(g("SaveImage", images=g("MaskToImage", mask=seen), filename_prefix=prefix + "-cut").node)
    return g, saved


def texture_of(g, body):
    m = g["materials"][0]["pbrMetallicRoughness"]["baseColorTexture"]["index"]
    v = g["bufferViews"][g["images"][g["textures"][m].get("source", 0)]["bufferView"]]
    o = v.get("byteOffset", 0)
    return np.asarray(Image.open(io.BytesIO(body[o : o + v["byteLength"]])).convert("RGB"))


class Thing:
    """The generated mesh with its picture, in our space, its corners apart where the picture is torn. `uv` runs downwards, as glTF has it."""

    def __init__(self, path, smooth=0):
        P, F, g, body = read(path)
        a = g["accessors"][g["meshes"][0]["primitives"][0]["attributes"]["TEXCOORD_0"]]
        v = g["bufferViews"][a["bufferView"]]
        uv = np.frombuffer(body, np.float32, a["count"] * 2, v.get("byteOffset", 0) + a.get("byteOffset", 0)).reshape(-1, 2).astype(float)
        P = np.stack([P[:, 0], -P[:, 2], P[:, 1]], 1)
        P = (P - [(P[:, 0].max() + P[:, 0].min()) / 2, (P[:, 1].max() + P[:, 1].min()) / 2, P[:, 2].min()]) / np.ptp(P[:, 2])
        _, first, back = np.unique(np.round(P * 1e5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
        back = back.reshape(-1)
        whole = back[F]
        whole = whole[(whole[:, 0] != whole[:, 1]) & (whole[:, 1] != whole[:, 2]) & (whole[:, 2] != whole[:, 0])]
        one = smoothed(P[first], whole, smooth) if smooth else P[first]
        self.points, self.faces, self.uv, self.normals = one[back], F, uv, normals_of(one, whole)[back]
        self.texture = texture_of(g, body)

    def drawn(self, camera, texture, high, ground=(200, 202, 205), light=.22, sure=None):
        """Its picture without lamps, a little darker where it turns away, so that its form can be told; and where it is, or how surely it is known."""
        s = onto.seen(self.points, *camera)
        two = high * 2
        who, at = onto.shown(s[:, :2] * two, s[:, 2], self.faces, two)
        j, i = np.nonzero(who >= 0)
        f, share = self.faces[who[j, i]], at[j, i]
        w = np.stack([share[:, 0], share[:, 1], 1 - share.sum(1)], 1)
        uv = np.einsum("ij,ijk->ik", w, self.uv[f])
        n = np.einsum("ij,ijk->ik", w, self.normals[f])
        n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
        c = onto.sampled(texture, uv[:, 0], uv[:, 1]) * (1 - light + light * np.clip(n @ camera[3], 0, 1))[:, None]
        out = np.full((two, two, 3), ground, np.float32)
        out[j, i] = c
        there = np.zeros((two, two, 2), np.float32)
        there[j, i, 0] = 1
        there[j, i, 1] = 1 if sure is None else onto.sampled(sure, uv[:, 0], uv[:, 1])[:, 0]
        small = lambda v: v.reshape(high, 2, high, 2, -1).mean((1, 3))  # noqa: E731
        there = small(there)
        return small(out), there[..., 0], there[..., 1]


def agree(a, b):
    """How far two outlines are the same: what they share of what either has."""
    a, b = a > .5, b > .5
    return (a & b).sum() / max((a | b).sum(), 1)


def picture(x):
    return Image.fromarray(np.asarray(x).clip(0, 255).astype(np.uint8))


class Painter:
    def __init__(self, comfy, name, words, thing, folder, size, high, apart=None):
        self.comfy, self.name, self.what, self.thing, self.folder, self.high, self.apart = comfy, name, words, thing, folder, high, apart
        self.under = np.asarray(picture(thing.texture).resize((size, size), Image.BICUBIC)).astype(np.float32)
        self.photo, self.colour = (onto.Layers(thing.points, thing.faces, thing.normals, thing.uv, size) for _ in range(2))
        self.now, self.sure = self.under, np.zeros((size, size), np.float32)
        self.t0 = time.time()

    def say(self, *what):
        print(f"{self.name} {time.time() - self.t0:4.0f} s ", *what, flush=True)

    def put(self, image, name):
        picture(image).convert("RGB").save(ROOT / "in" / f"{self.name}-{name}.png") if not isinstance(image, Image.Image) else image.convert("RGB").save(ROOT / "in" / f"{self.name}-{name}.png")
        return f"{self.name}-{name}.png"

    def best(self, text, view, models, mask, there, wide, high, prefix, good, seeds, judge=None):
        """The first picture whose outline is the mesh's, or the best of `seeds`."""
        found = None
        for seed in range(1, seeds + 1):
            g, (a, b) = redrawn(text, view, models, mask, seed, f"repaint/{self.name}-{prefix}", wide, high)
            files = self.comfy.run(g)
            new, cut = Image.open(files[a][0]).convert("RGB"), np.asarray(Image.open(files[b][0]).convert("L")) / 255.
            same = judge(cut) if judge else agree(cut, there)
            if found is None or same > found[0]:
                found = same, new, cut
            if same >= good:
                break
        return found

    def sheet(self, sides, model, cell=640, across=3, good=.93, seeds=3):
        cameras = [onto.camera(self.thing.points, *s) for s in sides]
        page = Image.new("RGB", (across * cell, -(-len(sides) // across) * cell), (200, 202, 205))
        outline = np.zeros(page.size[::-1])
        for k, c in enumerate(cameras):
            x, y = k % across * cell, k // across * cell
            view, there, _ = self.thing.drawn(c, self.under, cell)
            page.paste(picture(view), (x, y))
            outline[y : y + cell, x : x + cell] = there
        page.save(self.folder / "sheet-was.png")
        cells = [np.s_[k // across * cell : k // across * cell + cell, k % across * cell : k % across * cell + cell] for k in range(len(sides))]
        judge = lambda cut: float(np.mean([agree(cut[c], outline[c]) for c in cells]))  # noqa: E731
        same, new, cut = self.best(SHEET.format(n=len(sides), what=self.what), self.put(page, "sheet"), [model], None, outline, *page.size, "sheet", good, seeds, judge)
        new.save(self.folder / "sheet.png")
        held = [agree(cut[c], outline[c]) for c in cells]
        self.say(f"sheet, outlines {same:.3f}:", *(f"{h:.2f}" for h in held))
        # A view that has turned on the sheet would mislead: only those that stayed are models.
        self.model = [(s, new.crop((c[1].start, c[0].start, c[1].stop, c[0].stop))) for s, c, h in zip(sides, cells, held) if h > .88]

    def side(self, k, side, good=.95, seeds=3):
        camera = onto.camera(self.thing.points, *side)
        view, there, known = self.thing.drawn(camera, self.now, self.high, sure=self.sure)
        mask = self.open(there, known) if k else None
        way = lambda s: np.array([np.cos(np.radians(s[1])) * np.cos(np.radians(s[0])), np.cos(np.radians(s[1])) * np.sin(np.radians(s[0])), np.sin(np.radians(s[1]))])  # noqa: E731
        near = max(self.model, key=lambda m: way(m[0]) @ way(side), default=None)
        models = [self.put(near[1], "model")] if near and way(near[0]) @ way(side) > .6 else [f"{self.name}-first.png"] if way((0, 8)) @ way(side) > .3 else []
        place = " from behind, without a face or an eye" if abs(side[0]) > 110 else " from above" if side[1] > 40 else ""
        text = SIDE.format(what=self.what, place=place, model=MODEL if models else "")
        same, new, cut = self.best(text, self.put(view, "now"), models, mask, there, self.high, self.high, f"side{k}", good, seeds)
        picture(view).save(self.folder / f"{k}-was.png"), new.save(self.folder / f"{k}.png")
        self.laid(camera, new, cut, there, f"side {side[0]:.0f}:{side[1]:.0f}, outline {same:.3f}", f"{k}-colour", good=same)

    def shot(self, k, camera, good=.9, seeds=2):
        """From near by: all of it is drawn again, finer than what is there."""
        view, there, _ = self.thing.drawn(camera, self.now, self.high)
        same, new, cut = self.best(NEAR.format(what=self.what), self.put(view, "now"), [], None, there, self.high, self.high, f"shot{k}", good, seeds)
        picture(view).save(self.folder / f"shot{k}-was.png"), new.save(self.folder / f"shot{k}.png")
        self.laid(camera, new, np.maximum(cut, there > .5), there, f"shot {k}, outline {same:.3f}", f"shot{k}-colour", good=1, over=True)

    def open(self, there, known):
        from scipy.ndimage import gaussian_filter, maximum_filter
        free = maximum_filter(((known < .5 * there) & (there > .05)).astype(np.float32), 9)
        return self.put(np.repeat(gaussian_filter(free, 4).clip(0, 1)[..., None] * 255, 3, 2), "mask")

    def laid(self, camera, new, cut, there, said, name, good, over=False):
        cut = (cut > .5) & (there > .5)
        colours = new
        if self.apart:
            colours = self.apart(new)["albedo"]
            colours.save(self.folder / f"{name}.png")
        light = 0 if self.apart else .22
        share = self.colour.add(camera, np.asarray(colours), cut, light=light, much=good ** 4, over=over)
        self.photo.add(camera, np.asarray(new), cut, light=.22, much=good ** 4, over=over)
        self.now, self.sure = self.photo.texture(self.under)
        self.say(f"{said}, {share * 100:.0f}% of the skin")

    def done(self):
        texture, sure = self.colour.texture(self.under)
        picture(texture).save(self.folder / "texture.png"), picture(sure * 255).save(self.folder / "sure.png")
        picture(np.concatenate([self.thing.drawn(onto.camera(self.thing.points, *s), texture, 768)[0] for s in ((25, 8), (-25, 8), (75, 8), (180, 15))], 1)).save(self.folder / "check.png")
        self.say("done")


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("words", type=Path), a.add_argument("names", nargs="+"), a.add_argument("--size", type=int, default=4096), a.add_argument("--high", type=int, default=1024)
    a.add_argument("--sheet", default="0:8,60:8,-60:8,180:15,120:8,-120:8"), a.add_argument("--sides", default="0:8,50:8,-50:8,100:8,-100:8,145:8,-145:8,180:25,0:60")
    a.add_argument("--shots", type=Path, help="{name: [{eye, to, half}, ...]}: places near by, in the thing's own space"), a.add_argument("--apart", type=int, default=1), a.add_argument("--card-gb", type=float, default=4)
    a = a.parse_args()
    who = tomllib.loads(a.words.read_text())
    shots = json.loads(a.shots.read_text()) if a.shots else {}
    pairs = lambda text: [tuple(map(float, s.split(":"))) for s in text.split(",")]  # noqa: E731
    apart = None
    if a.apart:
        from apart import Apart
        apart = Apart()
    with Comfy(card_gb=a.card_gb) as comfy:
        for n in a.names:
            folder = HERE / "made" / n
            folder.mkdir(parents=True, exist_ok=True)
            thing = Thing(HERE / "glb" / f"{n}.glb", who[n].get("smooth", 40 if who[n]["kind"] == "animal" else 0))
            shutil.copy(ROOT / f"tmp/th/{n}.png", ROOT / "in" / f"{n}-first.png")
            p = Painter(comfy, n, who[n].get("called", who[n]["is"]), thing, folder, a.size, a.high, apart)
            p.sheet(pairs(a.sheet), f"{n}-first.png")
            for k, side in enumerate(pairs(a.sides)):
                p.side(k, side)
            for k, s in enumerate(shots.get(n, [])):
                p.shot(k, onto.looking(s["eye"], s["to"], s["half"]))
            p.done()


if __name__ == "__main__":
    main()
