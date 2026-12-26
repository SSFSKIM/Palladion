"""A mesh painted from all round by the picture model, one side after the other: each new side is shown with what is painted already, and only
the rest is open.

    python3 allround.py subjects.toml name ... [--size 4096] [--sides 0,50,-50,...] [--mask 1]     on a machine with a card, under l4-run
Reads things/glb/<name>.glb and tmp/th/<name>.png (its first picture); writes things/painted/<name>/: <k>-was.png, <k>.png, texture.png, sure.png.
"""
import argparse
import io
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

FIRST = (
    "The first picture is a computer model of {what}. Make it a real photograph of the same thing in exactly the same position, outline, pose, size and framing: nothing moves, nothing is added. "
    "The surface gets its real fine detail as in the second picture, seen from near. Flat, even, shadowless light from all sides, plain light grey background, sharp everywhere."
)
BEHIND = (
    "The picture shows {what} from behind or from above; a part of it is a real photograph and the rest is a blurred computer model. Make all of it one real photograph: the sharp part stays as it is, and the blurred part gets the same "
    "real fine detail, colours and pattern as the sharp part beside it, just as fine. There is no face and no eye here. Exactly the same position, outline, pose, size and framing: nothing moves, nothing is added. "
    "Flat, even, shadowless light from all sides, plain light grey background, sharp everywhere."
)
NEXT = (
    "The first picture shows {what} from another side; a part of it is a real photograph and the rest is a blurred computer model. Make all of it one real photograph: the sharp part stays as it is, and the blurred part gets the same "
    "real fine detail, colours and pattern as the sharp part and as the second picture. Exactly the same position, outline, pose, size and framing: nothing moves, nothing is added, no face or eye where there is none. "
    "Flat, even, shadowless light from all sides, plain light grey background, sharp everywhere."
)


def redrawn(text, view, model, mask, seed, prefix, wide, high):
    """`mask`: a picture in ComfyUI's input folder, white where it may paint; None: everywhere."""
    g = Graph()
    unet = g("UNETLoader", unet_name="flux-2-klein-4b-fp8.safetensors", weight_dtype="default")
    clip = g("CLIPLoader", clip_name="qwen_3_4b_fp8_mixed.safetensors", type="flux2", device="default")
    vae = g("VAELoader", vae_name="flux2-vae.safetensors")
    yes = g("CLIPTextEncode", text=text, clip=clip)
    no = g("ConditioningZeroOut", conditioning=yes)
    first = None
    for name in filter(None, (view, model)):
        latent = g("VAEEncode", pixels=g("LoadImage", image=name), vae=vae)
        first = first or latent
        yes, no = (g("ReferenceLatent", conditioning=c, latent=latent) for c in (yes, no))
    start = g("EmptyFlux2LatentImage", width=wide, height=high, batch_size=1)
    if mask:
        start = g("SetLatentNoiseMask", samples=first, mask=g("LoadImageMask", image=mask, channel="red"))
    out = g("SamplerCustomAdvanced", noise=g("RandomNoise", noise_seed=seed), guider=g("CFGGuider", model=unet, positive=yes, negative=no, cfg=1.0),
            sampler=g("KSamplerSelect", sampler_name="euler"), sigmas=g("Flux2Scheduler", steps=4, width=wide, height=high), latent_image=start)  # fmt: skip
    g("SaveImage", images=g("VAEDecode", samples=out, vae=vae), filename_prefix=prefix)
    return g


def texture_of(g, body):
    m = g["materials"][0]["pbrMetallicRoughness"]["baseColorTexture"]["index"]
    v = g["bufferViews"][g["images"][g["textures"][m].get("source", 0)]["bufferView"]]
    o = v.get("byteOffset", 0)
    return np.asarray(Image.open(io.BytesIO(body[o : o + v["byteLength"]])).convert("RGB"))


class Thing:
    """The generated mesh with its picture, in our space, as `glbs.thing` has it, but with the corners apart where the picture is torn."""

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
        self.points, self.faces, self.uv, self.normals = one[back], F, uv, normals_of(one, whole)[back]  # uv downwards, as glTF has it
        self.texture = texture_of(g, body)

    def drawn(self, camera, texture, high, ground=(200, 202, 205), light=.22, sure=None):
        """Its picture without lamps, a little darker where it turns away, so that its form can be told; and where it is."""
        s = onto.seen(self.points, *camera)
        two = high * 2
        who, at = onto.shown(s[:, :2] * two, s[:, 2], self.faces, two)
        j, i = np.nonzero(who >= 0)
        f, share = self.faces[who[j, i]], at[j, i]
        w = np.stack([share[:, 0], share[:, 1], 1 - share.sum(1)], 1)
        uv = np.einsum("ij,ijk->ik", w, self.uv[f])
        n = np.einsum("ij,ijk->ik", w, self.normals[f])
        n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
        c = onto.sampled(texture.astype(np.float32), uv[:, 0], uv[:, 1]) * (1 - light + light * np.clip(n @ camera[3], 0, 1))[:, None]
        out = np.full((two, two, 3), ground, np.float32)
        out[j, i] = c
        there = np.zeros((two, two), np.float32)
        there[j, i] = 1 if sure is None else onto.sampled(sure, uv[:, 0], uv[:, 1])[:, 0]
        small = lambda v: v.reshape(high, 2, high, 2, -1).mean((1, 3))  # noqa: E731
        return small(out), small(there)[..., 0]


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("words", type=Path), a.add_argument("names", nargs="+"), a.add_argument("--size", type=int, default=4096), a.add_argument("--high", type=int, default=1024)
    a.add_argument("--sides", default="0:8,50:8,-50:8,100:8,-100:8,150:8,-150:8,0:65,180:40"), a.add_argument("--mask", type=int, default=1), a.add_argument("--apart", type=int, default=0, help="1: the light is taken out of each picture before it is laid on"), a.add_argument("--out", default="painted"), a.add_argument("--seed", type=int, default=1), a.add_argument("--card-gb", type=float, default=8)
    a = a.parse_args()
    who = tomllib.loads(a.words.read_text())
    if a.apart:
        from apart import Apart
        apart = Apart()
    with Comfy(card_gb=a.card_gb) as comfy:
        for n in a.names:
            t0 = time.time()
            thing, folder = Thing(HERE / "glb" / f"{n}.glb", who[n].get("smooth", 40 if who[n]["kind"] == "animal" else 0)), HERE / a.out / n
            folder.mkdir(parents=True, exist_ok=True)
            shutil.copy(ROOT / f"tmp/th/{n}.png", ROOT / "in" / f"{n}-first.png")
            what = who[n]["shot"].split(", lying")[0].split(", on a")[0]
            cameras, pictures = [], []
            blurred = np.asarray(Image.fromarray(thing.texture).resize((a.size, a.size), Image.BICUBIC)).astype(np.float32)
            texture, sure = blurred, np.zeros((a.size, a.size), np.float32)
            layers = onto.Layers(thing.points, thing.faces, thing.normals, thing.uv, a.size)
            for k, side in enumerate(a.sides.split(",")):
                camera = onto.camera(thing.points, *map(float, side.split(":")))
                view, done = thing.drawn(camera, texture, a.high, sure=sure)
                _, there = thing.drawn(camera, texture, a.high)
                Image.fromarray(view.clip(0, 255).astype(np.uint8)).save(ROOT / "in" / f"{n}-now.png")
                shutil.copy(ROOT / "in" / f"{n}-now.png", folder / f"{k}-was.png")
                mask = None
                if a.mask and k:
                    from scipy.ndimage import gaussian_filter, maximum_filter
                    open_ = maximum_filter(((done < .5) & (there > .05)).astype(np.float32), 9)
                    Image.fromarray((gaussian_filter(open_, 4).clip(0, 1) * 255).astype(np.uint8)).convert("RGB").save(ROOT / "in" / f"{n}-mask.png")
                    mask = f"{n}-mask.png"
                files = comfy.run(redrawn((FIRST if not k else NEXT if abs(float(side.split(":")[0])) < 95 and float(side.split(":")[1]) < 30 else BEHIND).format(what=what), f"{n}-now.png", f"{n}-first.png" if abs(float(side.split(":")[0])) < 95 and float(side.split(":")[1]) < 30 or not a.mask else None, mask, a.seed + k, f"allround/{n}-{k}", a.high, a.high))
                new = Image.open(next(iter(files.values()))[0]).convert("RGB")
                new.save(folder / f"{k}.png")
                if a.apart:
                    t = time.time()
                    new = apart(new)["albedo"]
                    new.save(folder / f"{k}-colour.png")
                    print(f"    light taken out: {time.time() - t:.0f} s", flush=True)
                share = layers.add(camera, np.asarray(new), light=0 if a.apart else .22)
                texture, sure = layers.texture(blurred)
                print(f"{n} {side}: {share * 100:.0f}% seen so far, {time.time() - t0:.0f} s", flush=True)
            Image.fromarray(texture.clip(0, 255).astype(np.uint8)).save(folder / "texture.png")
            Image.fromarray((sure * 255).astype(np.uint8)).save(folder / "sure.png")
            Image.fromarray(np.concatenate([thing.drawn(onto.camera(thing.points, *s), texture, 768)[0] for s in ((25, 8), (-25, 8), (75, 8), (180, 15))], 1).clip(0, 255).astype(np.uint8)).save(folder / "check.png")


if __name__ == "__main__":
    main()
