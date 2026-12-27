"""A generated mesh painted anew by the picture model, sharp and without light, from all round and then from the shot's own cameras.

    python3 repaint.py subjects.toml name ... [--shots shots.json] [--size 4096]     with a card, under l4-run

1. *A sheet:* all sides of the mesh on one picture, redrawn as a whole: so the thing has one look, and no face behind. Each is brought back to the
   mesh's own pose by a slow warp and laid on it as a first painting.
2. *Side after side,* each shown with what is painted already, only the rest open, and its own place on the sheet as the model for it.
   A picture whose outline is not the mesh's is drawn again with another seed; the best of them is taken.
3. *Shots:* the same from places near by, where the film looks.
4. *Parts:* where on the skin the parts lie that the words name, the eyes, the leaves, asked of the same model as a map in plain colours.
5. *Light taken out* of every picture (`apart.py`); what is laid on the mesh in the end is colour alone.
Reads glb/<name>.glb here and tmp/th/<name>.png, its first picture; writes made/<name>/: texture.png (colour), sure.png, sheet.png, sides, check.png.
"""
import argparse
import contextlib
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
from glbs import calmed, eyes_of, faired, normals_of, one_piece, read, sealed, smoothed  # noqa: E402

EVEN = "Cross-polarised photograph: no shine, no highlights, no reflections anywhere, only the plain colours of the surface. Flat, even, shadowless light from all sides, plain light grey background, no cast shadow on the ground, all of it in focus and sharp from front to back."
TENT = "Photograph of bare metal in a white light tent: an even, soft shine from all sides without one hot spot, every fine ridge, scratch and crystal line of the metal straight, crisp and sharp. Plain light grey background, no cast shadow on the ground, all of it in focus and sharp from front to back."  # polarised, a metal looks like leather
HOLD = "exactly the same position, outline, pose, size and framing: nothing moves, nothing is added"
SHEET = (
    "The first picture is a sheet with {n} views of one computer model of {what}, turned a little from view to view. Make each view a real photograph of the same single subject, in exactly the same place "
    "on the sheet, with " + HOLD + ". The surface gets its real fine detail as in the second picture, of the same fineness and colours in all views. A view that shows no face in the model shows none in the photograph. " + EVEN + " No text, no lines."
)
SIDE = (
    "The first picture shows {what}{place}, a photograph that is not quite sharp, some of it already sharp. Make all of it one very sharp, detailed photograph with " + HOLD + ". The sharp part stays as it is; the rest gets the "
    "real fine detail of its surface, with the colours and the pattern that it has, just as fine as the sharp part beside it. {model}" + EVEN
)
MODEL = "The second picture shows the same subject from about the same side: take its look from there and not its position. "
NEAR = (
    "The first picture is a close view of a part of {what}, not quite sharp. Make it a real macro photograph of the same part with " + HOLD + ", with the finest real detail of its surface, as sharp as a very good lens shows it. "
    "The colours and the pattern stay. " + EVEN
)


# Where on the thing its parts lie: a map in plain colours, drawn by the same model and laid on the mesh as the colours are.
PARTS = "Turn this sheet of photographs into a sheet of flat colour maps, in exactly the same places and outlines: {parts}, and everything else plain black, the background black too. Only plain flat colours, no shading, no texture, no lines."
PLAIN = {"red": (0, .7), "green": (1, .5)}  # which channel, and how pure it has to be; two at a time: of four, one or two went wrong
SPOT = "Turn this sheet of photographs into a sheet of black pictures, in exactly the same places: everything is plain black but for the tip of the nose, beak or snout, which is a plain white spot in each view where it is seen."
SHEET_OF = [(0, 8), (60, 8), (-60, 8), (180, 15), (120, 8), (-120, 8)]  # from which sides, degrees round it and up
SHEET_BUILT = SIDES_BUILT = [(0, 25), (90, 25), (180, 25), (-90, 25), (0, 60), (180, 60)]  # a bare body, each time with an edge to the front as its photograph has it
SIDES_OF = [(0, 8), (50, 8), (-50, 8), (100, 8), (-100, 8), (145, 8), (-145, 8), (180, 25), (0, 60)]
OF_KIND = {"animal": ["the eyes"]}  # one that a thing lacks is laid on something else


def redrawn(text, view, models, mask, seed, prefix, wide, high, cut=True, keep=0):
    """The graph. `mask`: a picture in ComfyUI's input folder, white where it may paint; `cut`: also what of the new picture is the thing.
    `keep`: how much of the way from noise is left out, so that everything stays where the view has it and only what is fine is new."""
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
    sigmas = g("Flux2Scheduler", steps=8 if keep else 4, width=wide, height=high)
    if keep:
        sigmas, start = g("SplitSigmasDenoise", sigmas=sigmas, denoise=1 - keep)[1], first
    out = g("SamplerCustomAdvanced", noise=g("RandomNoise", noise_seed=seed), guider=g("CFGGuider", model=unet, positive=yes, negative=no, cfg=1.0),
            sampler=g("KSamplerSelect", sampler_name="euler"), sigmas=sigmas, latent_image=start)  # fmt: skip
    image = g("VAEDecode", samples=out, vae=vae)
    saved = [g("SaveImage", images=image, filename_prefix=prefix).node]
    if cut:
        seen = g("RemoveBackground", image=image, resolution=1024, bg_removal_model=g("LoadBackgroundRemovalModel", bg_removal_name="birefnet.safetensors"))
        saved.append(g("SaveImage", images=g("MaskToImage", mask=seen), filename_prefix=prefix + "-cut").node)
    return g, saved


def texture_of(g, body, what="baseColorTexture"):
    """A picture of its material: the colour, "metallicRoughnessTexture" (the gloss in its green) or "normalTexture"; none if it has none."""
    m = (g["materials"][0]["pbrMetallicRoughness"] | g["materials"][0]).get(what)
    if m is None:
        return None
    m = m["index"]
    v = g["bufferViews"][g["images"][g["textures"][m].get("source", 0)]["bufferView"]]
    o = v.get("byteOffset", 0)
    return np.asarray(Image.open(io.BytesIO(body[o : o + v["byteLength"]])).convert("RGB"))


class Thing:
    """The generated mesh with its picture, in our space, its corners apart where the picture is torn. `uv` runs downwards, as glTF has it."""

    def __init__(self, path, smooth=0, gloss=None, seal=False, known=False):
        P, F, g, body = read(path)
        a = g["accessors"][g["meshes"][0]["primitives"][0]["attributes"]["TEXCOORD_0"]]
        v = g["bufferViews"][a["bufferView"]]
        uv = np.frombuffer(body, np.float32, a["count"] * 2, v.get("byteOffset", 0) + a.get("byteOffset", 0)).reshape(-1, 2).astype(float)
        P = np.stack([P[:, 0], -P[:, 2], P[:, 1]], 1)
        F = one_piece(P, F)
        if seal and not known:
            P, F, uv = sealed(P, F, uv)
        Q = P[np.unique(F)]
        P = (P - [(Q[:, 0].max() + Q[:, 0].min()) / 2, (Q[:, 1].max() + Q[:, 1].min()) / 2, Q[:, 2].min()]) / np.ptp(Q[:, 2])
        _, first, back = np.unique(np.round(P * 1e5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
        back = back.reshape(-1)
        whole = back[F]
        whole = whole[(whole[:, 0] != whole[:, 1]) & (whole[:, 1] != whole[:, 2]) & (whole[:, 2] != whole[:, 0])]
        self.known = known
        one = P[first] if known else smoothed(P[first], whole, smooth) if smooth else calmed(P[first], whole, 0 if gloss == "polished" else 2.5)
        self.points, self.faces, self.uv, self.normals = one[back], F, uv, normals_of(one, whole)[back]
        self.texture, self.gloss, self.relief = (texture_of(g, body, w) for w in ("baseColorTexture", "metallicRoughnessTexture", "normalTexture"))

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


def sharp(luma, cut):
    """How sharp each place is beside the rest of the thing, .05 to 1: what the model left out of focus is no painted place."""
    from scipy.ndimage import gaussian_filter as g
    inside = np.maximum(g(cut.astype(float), 12), 1e-3)
    fine = np.where(cut, luma - g(luma, 2), 0)
    much = np.sqrt(g(fine * fine, 12) / inside)
    return np.clip(much / max(np.median(much[cut]), 1e-6) / .45, .05, 1) ** 2


def softened(view, known, much):
    """The mesh's own picture without the wrinkles and blots that the generator made up, where nothing is painted yet: they would be painted as real ones."""
    from scipy.ndimage import gaussian_filter
    soft = np.stack([gaussian_filter(view[..., c], much) for c in range(3)], -1)
    return view * known[..., None] + soft * (1 - known[..., None])


def registered(new, view, there, cut=None):
    """The new picture brought back to where the view has everything: the model lets a head turn or an ear lean by some pixels. A slow warp, found by
    how grey they are, both made equally soft."""
    import cv2
    from scipy.ndimage import gaussian_filter as g
    high = len(view)
    a, b = (g(np.asarray(x, np.float32).mean(2), high / 256) for x in (view, new))
    b = (b - b.mean()) / max(b.std(), 1e-6) * a.std() + a.mean()
    f = cv2.DISOpticalFlow_create(cv2.DISOPTICAL_FLOW_PRESET_MEDIUM)
    f.setFinestScale(2)
    way = f.calc(a.clip(0, 255).astype(np.uint8), b.clip(0, 255).astype(np.uint8), None)
    on = (there > .02).astype(np.float32)
    wide = high / 50
    way = np.stack([g(way[..., k] * on, wide) / (g(on, wide) + 1e-3) for k in (0, 1)], -1)
    y, x = np.mgrid[:high, :high].astype(np.float32)
    moved = lambda v, how: cv2.remap(np.asarray(v, np.float32), (x + way[..., 0]).astype(np.float32), (y + way[..., 1]).astype(np.float32), how, borderMode=cv2.BORDER_REPLICATE)  # noqa: E731
    out = picture(moved(new, cv2.INTER_CUBIC))
    return out if cut is None else (out, moved(cut, cv2.INTER_LINEAR))


def toned(new, view, there):
    """The new picture's fine part on the broad colours of what it was made from: each pass adds a little contrast and warmth, and a chain of them drifts."""
    from scipy.ndimage import gaussian_filter as g
    on, wide = (there > .5).astype(np.float32), len(view) / 40
    much = g(on, wide) + 1e-3
    broad = lambda x: np.stack([g(np.asarray(x, np.float32)[..., c] * on, wide) / much for c in range(3)], -1)  # noqa: E731
    return picture(np.where(on[..., None] > 0, np.asarray(new, np.float32) - broad(new) + broad(view), new))


def alike(new, view, there):
    """How far the broad colours of the two are the same in their places, 1 at best: a figure turned round keeps its outline and not these."""
    from scipy.ndimage import gaussian_filter as g
    high, on = len(view), there > .5
    a, b = (np.stack([g(np.asarray(x, np.float32)[..., c], high / 40)[on] for c in range(3)]) for x in (view, new))
    a, b = (x - x.mean(1, keepdims=True) for x in (a, b))
    return float((a * b).sum() / max(np.sqrt((a * a).sum() * (b * b).sum()), 1e-6))


def picture(x):
    return Image.fromarray(np.asarray(x).clip(0, 255).astype(np.uint8))


class Painter:
    def __init__(self, comfy, name, words, thing, folder, size, high, soft=4.0, metal=False):
        self.comfy, self.name, self.what, self.thing, self.folder, self.high = comfy, name, words, thing, folder, high
        self.under = np.asarray(picture(thing.texture).resize((size, size), Image.BICUBIC)).astype(np.float32)
        self.photo, self.pictures = onto.Layers(thing.points, thing.faces, thing.normals, thing.uv, size), []
        self.now, self.sure = self.under, np.zeros((size, size), np.float32)
        self.places, self.soft, self.light = {}, soft, TENT if metal else EVEN  # pixels of 1024
        self.t0 = time.time()

    def say(self, *what):
        print(f"{self.name} {time.time() - self.t0:4.0f} s ", *what, flush=True)

    def put(self, image, name):
        picture(image).convert("RGB").save(ROOT / "in" / f"{self.name}-{name}.png") if not isinstance(image, Image.Image) else image.convert("RGB").save(ROOT / "in" / f"{self.name}-{name}.png")
        return f"{self.name}-{name}.png"

    def best(self, text, view, models, mask, there, wide, high, prefix, good, seeds, judge=None, keep=0):
        """The first picture whose outline is the mesh's, or the best of `seeds`."""
        found = None
        for seed in range(1, seeds + 1):
            g, (a, b) = redrawn(text.replace(EVEN, self.light), view, models, mask, seed, f"repaint/{self.name}-{prefix}", wide, high, keep=keep)
            files = self.comfy.run(g)
            new, cut = Image.open(files[a][0]).convert("RGB"), np.asarray(Image.open(files[b][0]).convert("L")) / 255.
            same = judge(new, cut) if judge else agree(cut, there)
            if found is None or same > found[0]:
                found = same, new, cut
            if same >= good:
                break
        return found

    def sheet(self, sides, model, cell=800, across=3, good=.9, seeds=4):
        cameras = [onto.camera(self.thing.points, *s) for s in sides]
        page = Image.new("RGB", (across * cell, -(-len(sides) // across) * cell), (200, 202, 205))
        outline = np.zeros(page.size[::-1])
        for k, c in enumerate(cameras):
            x, y = k % across * cell, k // across * cell
            view, there, _ = self.thing.drawn(c, self.under, cell)
            view = softened(view, 0 * there, self.soft * cell / 1024)
            page.paste(picture(view), (x, y))
            outline[y : y + cell, x : x + cell] = there
        page.save(self.folder / "sheet-was.png")
        cells = [np.s_[k // across * cell : k // across * cell + cell, k % across * cell : k % across * cell + cell] for k in range(len(sides))]
        was = np.asarray(page)

        def back(new, cut, blank=self.thing.known):
            """Each view brought back to its place on the mesh, and how well it lies there; 0 where the model turned it round."""
            for c in cells:
                own, there = new.crop((c[1].start, c[0].start, c[1].stop, c[0].stop)), cut[c]
                if not blank:  # on a bare form there is nothing to tell by where a line belongs
                    own, there = registered(own, was[c], outline[c], there)
                yield own, there, agree(there, outline[c]) * (blank or alike(np.asarray(own), was[c], outline[c]) > .75)

        judge = lambda new, cut: float(np.mean([held for _, _, held in back(new, cut)]))  # noqa: E731
        same, new, cut = self.best(SHEET.format(n=len(sides), what=self.what), self.put(page, "sheet"), [model], None, outline, *page.size, "sheet", good, seeds, judge)
        new.save(self.folder / "sheet.png")
        # Laid on the mesh as a first painting, from which every side begins.
        self.model, held = [], []
        for s, c, camera, (own, there, holds) in zip(sides, cells, cameras, back(new, cut)):
            held.append(holds)
            if holds > .85:
                self.model.append((s, own))
                self.photo.add(camera, np.asarray(own), (there > .5) & (outline[c] > .5), light=.22, much=holds ** 4)
        self.under, _ = self.photo.texture(self.under)
        self.now = self.under
        if self.model:
            picture(np.concatenate([np.asarray(m) for _, m in self.model], 1)).save(self.folder / "sheet-moved.png")
        (self.folder / "sheet.json").write_text(json.dumps([s for s, _ in self.model]))
        self.photo = onto.Layers(self.thing.points, self.thing.faces, self.thing.normals, self.thing.uv, self.under.shape[0])
        self.say(f"sheet, outlines {same:.3f}, brought back:", *(f"{h:.2f}" for h in held))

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
        new, cut = registered(new, view, there, cut)
        new = toned(new, view, there)
        same = agree(cut, there)
        picture(view).save(self.folder / f"{k}-was.png"), new.save(self.folder / f"{k}.png")
        self.laid(camera, new, there, f"side {side[0]:.0f}:{side[1]:.0f}, outline {same:.3f}", f"{k}.png", good=same)

    def shot(self, k, camera, good=0, seeds=1, high=1536, keep=.375):
        """From near by: all of it is drawn again, finer than what is there."""
        view, there, _ = self.thing.drawn(camera, self.now, high)
        same, new, cut = self.best(NEAR.format(what=self.what), self.put(view, "now"), [], None, there, high, high, f"shot{k}", good, seeds, keep=keep)
        new = toned(registered(new, view, there), view, there)
        picture(view).save(self.folder / f"shot{k}-was.png"), new.save(self.folder / f"shot{k}.png")
        self.laid(camera, new, there, f"shot {k}, outline {same:.3f}", f"shot{k}.png", good=1, over=True)

    def open(self, there, known):
        from scipy.ndimage import gaussian_filter, maximum_filter
        free = maximum_filter(((known < .5 * there) & (there > .05)).astype(np.float32), 9)
        return self.put(np.repeat(gaussian_filter(free, 4).clip(0, 1)[..., None] * 255, 3, 2), "mask")

    def laid(self, camera, new, there, said, name, good, over=False):
        much = good ** 4 * sharp(np.asarray(new.convert("L"), float), there > .5)
        share = self.photo.add(camera, np.asarray(new), there > .5, light=.22, much=much, over=over)
        self.pictures.append(dict(file=name, camera=[np.asarray(c).tolist() for c in camera], good=good, over=over))
        self.now, self.sure = self.photo.texture(self.under)
        self.say(f"{said}, {share * 100:.0f}% of the skin")

    def head(self, half=.45, far=6.0):
        """Six cameras round what lies behind the nose, from near by: no head is much larger than its animal is high, however long that is."""
        nose, middle = np.array(self.places["nose"]), self.thing.points[np.unique(self.thing.faces)].mean(0)
        ahead = (nose - middle) * [1, 1, 0]
        ahead /= max(np.linalg.norm(ahead), 1e-6)
        to = nose - .5 * half * ahead
        way = lambda a, up: np.array([np.cos(a) * ahead[0] - np.sin(a) * ahead[1], np.sin(a) * ahead[0] + np.cos(a) * ahead[1], np.tan(up)]) * np.cos(up)  # noqa: E731
        return [onto.looking(to + far * way(*np.radians(s)), to, half / far) for s in ((0, 8), (45, 8), (-45, 8), (0, 50), (85, 8), (-85, 8))]

    def parts(self, sides, words, cell=640, across=3):
        """Where the parts named by `words` lie on the skin: one picture each, part-0.png ..., and the place of each part's middle. `sides`: pairs of degrees, or cameras."""
        cameras = [onto.camera(self.thing.points, *s) if len(s) == 2 else s for s in sides]
        page, there = Image.new("RGB", (across * cell, -(-len(sides) // across) * cell), (200, 202, 205)), []
        for k, c in enumerate(cameras):
            view, seen, _ = self.thing.drawn(c, self.now, cell)
            page.paste(picture(view), (k % across * cell, k // across * cell)), there.append(seen)
        page.save(self.folder / "sheet-made.png")
        view = self.put(page, "made")
        for first in range(0, len(words), len(PLAIN)):
            plain = dict(zip(PLAIN, words[first:]))
            text = PARTS.format(parts=", ".join(f"{w} pure {c}" for c, w in plain.items()))
            g, (a,) = redrawn(text, view, [], None, 1, f"repaint/{self.name}-parts", *page.size, cut=False)
            flat = Image.open(self.comfy.run(g)[a][0]).convert("RGB")
            flat.save(self.folder / f"sheet-parts-{first}.png")
            flat = np.asarray(flat).astype(float)
            for n, (c, w) in enumerate(plain.items(), first):
                channel, least = PLAIN[c]
                own, others = flat[..., channel], np.delete(flat, channel, 2).max(2)
                sure = np.clip(((own - others) / np.maximum(own, 1) - least) / .15, 0, 1)
                sure *= np.clip((own / max(np.quantile(own[sure > .5], .99) if (sure > .5).any() else 255, 120) - .6) / .1, 0, 1)  # a dark one is no pure one
                layers = onto.Layers(self.thing.points, self.thing.faces, self.thing.normals, self.thing.uv, 2048, broad=1)
                for k, camera in enumerate(cameras):
                    x, y = k % across * cell, k // across * cell
                    layers.add(camera, np.repeat(sure[y : y + cell, x : x + cell, None] * 255, 3, 2), there[k] > .5, inset=0)
                out, _ = layers.texture(np.zeros((2048, 2048, 3), np.float32))
                picture(out[..., 0]).save(self.folder / f"part-{n}.png")
                much = np.clip(out[layers.j, layers.i, 0] / 255 - .5, 0, 1)
                self.places[w] = [round(float(np.median(layers.p[much > 0, i])), 4) for i in range(3)] if (much > 0).sum() > 40 else None
                self.say(f"{w}: {(much > 0).mean() * 100:.1f}% of the skin, about", self.places[w])

    def nose(self, sides, cell=640, across=3):
        """Where the coat runs away from: the tip of the nose, in the middle of white spots that are no eyes."""
        g, (a,) = redrawn(SPOT, f"{self.name}-made.png", [], None, 1, f"repaint/{self.name}-nose", across * cell, -(-len(sides) // across) * cell, cut=False)
        white = Image.open(self.comfy.run(g)[a][0]).convert("RGB")
        white.save(self.folder / "sheet-nose.png")
        white, eyes, found = np.asarray(white).min(2), np.asarray(Image.open(self.folder / "part-0.png")) / 255., []
        for k, s in enumerate(sides):
            x, y, camera = k % across * cell, k // across * cell, onto.camera(self.thing.points, *s)
            q = onto.seen(self.thing.points, *camera)
            who, at = onto.shown(q[:, :2] * cell, q[:, 2], self.thing.faces, cell)
            j, i = np.nonzero((who >= 0) & (white[y : y + cell, x : x + cell] > 200))
            if len(j):
                f, share = self.thing.faces[who[j, i]], at[j, i]
                w = np.stack([share[:, 0], share[:, 1], 1 - share.sum(1)], 1)
                uv, p = np.einsum("ij,ijk->ik", w, self.thing.uv[f]), np.einsum("ij,ijk->ik", w, self.thing.points[f])
                found.append(p[onto.sampled(eyes, uv[:, 0], uv[:, 1])[:, 0] < .2])
        found = np.concatenate(found) if found else np.zeros((0, 3))
        if len(found) > 20:
            middle = found[np.argmin([np.sort(np.linalg.norm(found - p, axis=1))[len(found) // 2] for p in found[:: max(1, len(found) // 200)]]) * max(1, len(found) // 200)]
            self.places["nose"] = [round(float(v), 4) for v in np.median(found[np.linalg.norm(found - middle, axis=1) < .1], 0)]
        self.say("the nose is at", self.places.get("nose"))

    def face(self, sides):
        """The nose, and then the eyes once more, from near by."""
        self.nose(sides)
        if self.places.get("nose"):
            self.parts(self.head(), ["the eyes"])

    def kept(self):
        """The mesh's own colours, gloss and relief, as its maker delivered them."""
        for name, v in (("texture", self.thing.texture), ("gloss", self.thing.gloss), ("relief", self.thing.relief)):
            if v is not None:
                v = np.repeat(v[..., 1:2], 3, 2) if name == "gloss" else v
                picture(v).resize((len(self.now),) * 2, Image.LANCZOS).save(self.folder / f"{name}.png")
        self.done()

    def again(self, near):
        """Where the last painting ended: from its files. `near`: with the places painted from near by, else without them, for they are to be made anew."""
        self.under = self.now = np.asarray(Image.open(self.folder / "first.png")).astype(np.float32)
        for p in json.loads((self.folder / "pictures.json").read_text()):
            if near or not p["over"]:
                camera, new = camera_of(p), Image.open(self.folder / p["file"]).convert("RGB")
                there = np.isfinite(onto.depths(onto.seen(self.thing.points, *camera)[:, :2] * new.width, onto.seen(self.thing.points, *camera)[:, 2], self.thing.faces, new.width))
                self.photo.add(camera, np.asarray(new), there, light=.22, much=p["good"] ** 4 * sharp(np.asarray(new.convert("L"), float), there), over=p["over"])
                self.pictures.append(p)
        self.now, self.sure = self.photo.texture(self.under)
        self.places, self.model = json.loads((self.folder / "parts.json").read_text()), []
        if (f := self.folder / "sheet.json").exists() and (sides := json.loads(f.read_text())):
            whole = np.asarray(Image.open(self.folder / "sheet-moved.png").convert("RGB"))
            self.model = [(tuple(s), Image.fromarray(m)) for s, m in zip(sides, np.split(whole, len(sides), 1))]
        self.say("as it was painted")

    def noted(self):
        (self.folder / "parts.json").write_text(json.dumps(self.places))  # {words: the middle of it or null}, in the order of part-0.png ...
        (self.folder / "pictures.json").write_text(json.dumps(self.pictures))

    def done(self):
        t, f = self.thing, self.folder
        np.savez(f / "thing.npz", points=t.points, faces=t.faces, normals=t.normals, uv=t.uv), self.noted()
        picture(self.under).save(f / "first.png"), picture(self.now).save(f / "photo.png")


def camera_of(p):
    *axes, half = p["camera"]
    return (*map(np.array, axes), half)


def without_light(apart, new, on, seeds=3):
    """The picture's colours alone. Now and then the model leaves most of the thing black, or one flat colour without its seeds: then again, and at last the picture as it is."""
    from scipy.ndimage import gaussian_filter as g
    fine = lambda x: np.median(np.abs(x - g(x, len(x) / 90))[on]) / (x[on].mean() + 10)  # noqa: E731
    was = np.asarray(new.convert("L"), np.float32)
    for seed in range(42, 42 + seeds):
        colours = apart(new, seed=seed)["albedo"]
        now = np.asarray(colours.convert("L"), np.float32)
        if ((now < 8) & (was > 40))[on].mean() < .03 and fine(now) > .25 * fine(was):
            return colours
    print("   the light not taken out of one picture", flush=True)
    return new


def coloured(photo, colours, there):
    """The photograph without its light. The broad colours are the model's, which tells light from paint. What is finer is the photograph's own, for the
    model smooths seeds and hairs away, but not where the photograph shines, or lies in a crack, and the model's does not. The fine part, the broad one, and
    the photograph's own broad one, all of 255."""
    from scipy.ndimage import gaussian_filter as g
    from scipy.ndimage import maximum_filter
    step = lambda x, lo, hi: (t := np.clip((x - lo) / (hi - lo), 0, 1)) * t * (3 - 2 * t)  # noqa: E731
    a, b = (np.asarray(x, np.float32) for x in (photo, colours))
    on, wide, grey = there.astype(np.float32), len(a) / 45, np.array([.3, .59, .11], np.float32)
    broad = lambda x, w: np.stack([g(x[..., c] * w, wide) for c in range(3)], -1) / (g(w, wide) + 1e-4)[..., None]  # noqa: E731
    low, take = broad(b, on), np.zeros_like(on)
    for _ in range(3):
        mine = broad(a, on * (1 - .95 * take))
        more = (a - mine) @ grey / (mine @ grey + 12) - (b - low) @ grey / (low @ grey + 12)
        take = np.maximum(step(more, .12, .4), .7 * step(-more, .4, .8))
        take = np.clip(g(take, len(a) / 1000) * 1.3, 0, 1)
    # A skin's colour doesn't follow the light that fell on it. Light is what the photograph has beyond the model's colours; where that is more than round about,
    # both keep a pale patch: the photograph all of it, with its rim, the model a share, which is told by how its own colours rise with the light, by channel.
    near, far = (lambda x: g(x * on, wide / 3) / (g(on, wide / 3) + 1e-4)), (lambda x: g(x * on, 4 * wide) / (g(on, 4 * wide) + 1e-4))
    light = near(np.log((a @ grey + 12) / (b @ grey + 12)))
    light = np.maximum(light - far(light), 0) * on
    take = np.maximum(take, step(maximum_filter(light, int(wide / 2)), .015, .06))
    tone = np.stack([near(np.log(b[..., c] + 12)) - far(np.log(b[..., c] + 12)) for c in range(3)], -1)
    lit = light > .03
    leak = np.clip([(tone[lit][:, c] * light[lit]).sum() / max((light[lit] ** 2).sum(), 1e-6) for c in range(3)], 0, .6) if lit.sum() > 400 else np.zeros(3)
    b = (b + 12) * np.exp(-light[..., None] * leak) - 12
    low = broad(b, on)
    much = np.clip((low @ grey + 12) / (mine @ grey + 12), .6, 1.7)[..., None]
    return (a - mine) * much * (1 - take[..., None]) + (b - low) * take[..., None], low, mine, light


def unslipped(all_, step=12, some=4000, most=16):
    """The broad colours of all pictures (each with the photograph's own, and where the thing is) so that one photographed colour loses its light in every
    picture as it does in the others: now and then the model takes a red for a dark one, in one picture alone."""
    from scipy.ndimage import gaussian_filter as g
    from scipy.ndimage import zoom
    from scipy.spatial import cKDTree
    rng, had, off, out = np.random.default_rng(0), [], [], []
    for low, mine, there in all_:
        k = rng.choice(np.flatnonzero(there), some)
        had.append(mine.reshape(-1, 3)[k]), off.append((low - mine).reshape(-1, 3)[k])
    for i, (low, mine, there) in enumerate(all_):
        others = [k for k in range(len(all_)) if k != i] or [i]
        tree, offs = cKDTree(np.concatenate([had[k] for k in others])), np.concatenate([off[k] for k in others])
        slip = (low - mine)[::step, ::step] - np.median(offs[tree.query(mine[::step, ::step], 160, workers=8)[1]], 2)
        on = there[::step, ::step].astype(np.float32)
        slip = np.stack([g(slip[..., c] * on, 2) / (g(on, 2) + 1e-3) for c in range(3)], -1)
        slip -= np.clip(slip, -most, most)
        slip = np.stack([zoom(slip[..., c], np.array(low.shape[:2]) / slip.shape[:2], order=1) for c in range(3)], -1)
        out.append(low - slip)
        print(f"   slip {np.abs(slip[there]).mean():.0f}", end="")
    print(flush=True)
    return out


GRAIN = {"waxy": ((.03, .015), (.009, .03)), "wet": ((.02, .02), (.006, .04)), "satin": ((.006, .05),)}  # by gloss: how wide its dents are, shares of its size, and how steep


def noise(p, seed):
    """Smooth hills and hollows in space, about 1 wide and between -1 and 1: by place and not by where a picture has it, so that no seam shows."""
    cell = np.floor(p).astype(np.int64)
    t = (p - cell).astype(np.float32)
    t, out = t * t * t * (t * (t * 6 - 15) + 10), np.zeros(len(p), np.float32)
    for c in np.ndindex(2, 2, 2):
        q = (cell + c).astype(np.uint64)
        h = q[:, 0] * np.uint64(0x9E3779B97F4A7C15) ^ q[:, 1] * np.uint64(0xC2B2AE3D27D4EB4F) ^ (q[:, 2] + np.uint64(seed)) * np.uint64(0x165667B19E3779F9)
        h = (h ^ h >> np.uint64(29)) * np.uint64(0xBF58476D1CE4E5B9)
        out += np.prod([t[:, k] if c[k] else 1 - t[:, k] for k in range(3)], 0) * ((h >> np.uint64(40)).astype(np.float32) / 2 ** 23 - 1)
    return out


def relief(texture, points, faces, uv, deep=.0045, broad=.006, gloss=None):
    """The fine relief that the paint tells of, as a normal map: what is darker than round about lies deeper, a pit, the gap between two barbs. Lengths are shares of the height."""
    from scipy.ndimage import binary_erosion
    from scipy.ndimage import gaussian_filter as g
    size = len(texture)
    who, at = onto.texels(uv, faces, size)
    on = who >= 0
    a, b, c = (faces[:, k] for k in range(3))
    area = np.linalg.norm(np.cross(points[b] - points[a], points[c] - points[a]), axis=1).sum()
    texel = np.sqrt(area / on.sum())  # how long one is on the thing
    luma, w = texture.astype(np.float32) @ np.array([.3, .59, .11], np.float32) / 255, on.astype(np.float32)
    soft = lambda x, s: g(x * w, s) / (g(w, s) + 1e-3)  # noqa: E731
    fine = soft(luma, .8) - soft(luma, broad / texel)
    usual = 2.5 * soft(np.sqrt(np.abs(fine)), 8 * broad / texel) ** 2 + 1e-4  # how strong it is round about: a speck alone on a smooth skin is a colour, not a pit
    fine = np.clip(usual * np.tanh(fine / usual), -.15, .15) * deep / texel
    if gloss in GRAIN:  # what is smooth to the eye is not smooth to a lamp: the edge of its shine breaks up
        w_ = np.stack([at[on][:, 0], at[on][:, 1], 1 - at[on].sum(1)], 1)
        p = np.einsum("ij,ijk->ik", w_, points[faces[who[on]]]) / np.ptp(points[np.unique(faces)], axis=0).max()
        for k, (wide, steep) in enumerate(GRAIN[gloss]):
            fine[on] += noise(p / wide + 100, k) * steep * wide / .77 * np.ptp(points[np.unique(faces)], axis=0).max() / texel
    inner = binary_erosion(on, iterations=2)
    x, y = (np.where(inner & np.roll(on, 1, k) & np.roll(on, -1, k), (np.roll(fine, -1, k) - np.roll(fine, 1, k)) / 2, 0) for k in (1, 0))
    n = np.stack([-x, y, np.ones_like(x)], -1)  # y upwards in the picture
    return picture((n / np.linalg.norm(n, axis=-1, keepdims=True) * .5 + .5) * 255 + .5)


def eyes(folder):
    """eyes.json: where an eye goes, how broad, and the colour round its pupil; the generator's own are lumps with a painted glint. From the part whose words say "eye"."""
    words, out = json.loads((folder / "parts.json").read_text()), []
    d, photo = np.load(folder / "thing.npz"), np.asarray(Image.open(folder / "photo.png").convert("RGB"), np.float32) / 255
    for k, w in enumerate(words):
        if "eye" in w and (folder / f"part-{k}.png").exists():
            much = onto.sampled(np.asarray(Image.open(folder / f"part-{k}.png").convert("L"), np.float32) / 255, *d["uv"].T)[:, 0]
            seen = onto.sampled(photo, *d["uv"].T)
            for eye in eyes_of(d["points"], d["faces"], much, seen @ [.3, .59, .11]):
                near = np.linalg.norm(d["points"] - eye["at"], axis=1) < .5 * eye["broad"]
                c, l = seen[near], (seen[near] @ [.3, .59, .11])
                lo, hi = np.quantile(l, [.25, .6])  # neither the pupil nor the glint
                out.append(eye | dict(colour=np.median(c[(l >= lo) & (l <= hi)], 0).round(3).tolist()))
    if out:  # one animal's are of one colour: the darker, for the paler has some lid in it
        dark = min((e["colour"] for e in out), key=sum)
        out = [e | dict(colour=dark) for e in out]
    (folder / "eyes.json").write_text(json.dumps(out))
    print("   eyes", [(e["at"], e["broad"], e["colour"]) for e in out], flush=True)


def bare(folder, apart, size=4096):
    """The light taken out of every picture, and the colours alone laid on the mesh as the pictures were: texture.png."""
    t0, d = time.time(), np.load(folder / "thing.npz")
    points, faces, uv = d["points"], d["faces"], d["uv"]
    words = json.loads((folder / "words.json").read_text()) if (folder / "words.json").exists() else {}
    metal = words.get("metal")
    layers, all_, shone = onto.Layers(points, faces, d["normals"], uv, size), [], np.zeros(len(points))
    for p in json.loads((folder / "pictures.json").read_text()):
        camera, new = camera_of(p), Image.open(folder / p["file"]).convert("RGB")
        q = onto.seen(points, *camera)
        there = np.isfinite(onto.depths(q[:, :2] * new.width, q[:, 2], faces, new.width))
        kept = folder / p["file"].replace(".png", "-colour.png")
        if not kept.exists() or kept.stat().st_mtime < (folder / p["file"]).stat().st_mtime:
            apart = apart if hasattr(apart, "pipe") else apart()
            without_light(apart, new, there).save(kept)
        *parts, light = coloured(new, Image.open(kept).convert("RGB"), there)
        all_.append((p, camera, new, there, *parts))
        if words.get("kind") != "animal" and not metal:
            z = onto.depths(q[:, :2] * new.width, q[:, 2], faces, new.width)
            i, j = (np.clip(q[:, k] * new.width, 0, new.width - 1).astype(int) for k in (0, 1))
            faces_it = d["normals"] @ camera[3] > .45
            on = faces_it & (q[:, 2] < z[j, i] + .01 * np.ptp(points, axis=0).max())
            shone[on] = np.maximum(shone[on], light[j[on], i[on]])
    if metal:  # it has no colour but in what it mirrors, and it was photographed in an even, white room: its colours are the photograph's, without the broad light and shade
        whole = np.median(np.concatenate([mine[there][::50] for *_, there, _, _, mine in all_]), 0)
        all_ = [(p, camera, new, there, (np.asarray(new, np.float32) - mine) * .7, mine, mine) for p, camera, new, there, _, _, mine in all_]
        lows = [(.25 * mine + .75 * whole) * 1.25 for *_, mine in all_]
    else:
        lows = unslipped([(low, mine, there) for *_, there, _, low, mine in all_])
    for (p, camera, new, there, fine, _, _), low in zip(all_, lows):
        colours = fine + low
        picture(colours).save(folder / p["file"].replace(".png", "-skin.png"))
        layers.add(camera, colours.clip(0, 255), there, much=p["good"] ** 4 * sharp(np.asarray(new.convert("L"), float), there), over=p["over"])
    texture, sure = layers.texture(np.asarray(Image.open(folder / "first.png")).astype(np.float32))
    picture(texture).save(folder / "texture.png"), picture(sure * 255).save(folder / "sure.png"), relief(texture, points, faces, uv, gloss=words.get("gloss")).save(folder / "relief.png")
    if (shone > .06).any():
        _, first, back = np.unique(np.round(points * 1e5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
        back = back.reshape(-1)
        W = back[faces]
        W = W[(W[:, 0] != W[:, 1]) & (W[:, 1] != W[:, 2]) & (W[:, 2] != W[:, 0])]
        one, places = faired(points[first], W, np.bincount(back, shone > .06) > 0)
        moved = np.linalg.norm(one - points[first], axis=1).max() / np.ptp(points, axis=0).max()
        np.savez(folder / "thing.npz", points=one[back], faces=faces, normals=normals_of(one, W)[back], uv=uv)
        print(f"   drawn smooth under a shine: {places} places, by at most {100 * moved:.2f}% of its size", flush=True)
    eyes(folder)
    print(f"{folder.name} {time.time() - t0:4.0f} s  the light taken out", flush=True)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("words", type=Path), a.add_argument("names", nargs="+"), a.add_argument("--size", type=int, default=4096), a.add_argument("--high", type=int, default=1024)
    a.add_argument("--shots", type=Path, help="{name: [{eye, to, half}, ...]}: places near by, in the thing's own space"), a.add_argument("--do", default="all", choices=("all", "paint", "shots", "parts", "bare"), help="paint; shots: only from near by, on what is painted; parts: only where they are; bare: the light taken out"), a.add_argument("--keep", type=float, default=.375), a.add_argument("--card-gb", type=float, default=8)
    a = a.parse_args()
    who = tomllib.loads(a.words.read_text())
    shots = json.loads(a.shots.read_text()) if a.shots else {}
    with Comfy(card_gb=a.card_gb) if a.do != "bare" else contextlib.nullcontext() as comfy:
        for n in a.names if comfy else ():
            folder = HERE / "made" / n
            folder.mkdir(parents=True, exist_ok=True)
            thing = Thing(HERE / "glb" / f"{n}.glb", who[n].get("smooth", 40 if who[n]["kind"] == "animal" else 0))
            shutil.copy(ROOT / f"tmp/th/{n}.png", ROOT / "in" / f"{n}-first.png")
            p = Painter(comfy, n, who[n].get("called", who[n]["is"]), thing, folder, a.size, a.high, who[n].get("soft", 4.0 if who[n]["kind"] == "animal" else 1.0))
            if a.do in ("shots", "parts"):
                p.again(near=a.do == "parts")
            else:
                p.sheet(SHEET_OF, f"{n}-first.png")
                for k, side in enumerate(SIDES_OF):
                    p.side(k, side)
            for k, s in enumerate(shots.get(n, []) if a.do != "parts" else []):
                p.shot(k, onto.looking(s["eye"], s["to"], s["half"]), keep=a.keep)
            if a.do != "shots" and (words := who[n].get("parts", OF_KIND.get(who[n]["kind"]))):
                p.parts(SHEET_OF, words)
                if who[n]["kind"] == "animal":
                    p.face(SHEET_OF)
            p.done()
    if a.do in ("all", "bare"):
        from apart import Apart
        for n in a.names:
            bare(HERE / "made" / n, Apart, a.size)


if __name__ == "__main__":
    main()
