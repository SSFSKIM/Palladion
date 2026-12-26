"""Pictures from words: every subject of `subjects.toml` as a whole figure, and the head of a person alone.

    python3 pictures.py draw [--with zimage|klein] [--what figure,head] [--seeds 1,2,3] [subject ...]
    python3 pictures.py close --from picks.toml [--seeds 1,2]     the same person near, as dressed, from the figure chosen
    python3 pictures.py head --from picks.toml [--seeds 1,2]      the same person's head alone, bare
    python3 pictures.py figure --from picks.toml [--seeds 1,2]    the same person whole, from the head chosen

Written to ~/pbw/out/pictures/<subject>-<what>-<model>-<seed>.png. `--minutes` ends it before a queue's limit does.
Z-Image-Turbo (Apache-2.0) draws people best; FLUX.2-klein-4B (Apache-2.0) draws and also takes a picture as its
model, which is how the head and the figure come to be the same person.
"""

from __future__ import annotations

import argparse
import os
import shutil
import time
import tomllib
from pathlib import Path

from comfy import ROOT, Comfy, Graph

HERE = Path(__file__).resolve().parent
SUBJECTS = tomllib.loads((HERE / "subjects.toml").read_text())
if own := os.environ.get("SUBJECTS"):  # an author's file: subjects of its own, with the sentences and styles of ours
    own = tomllib.loads(Path(own).read_text())
    SUBJECTS = {**SUBJECTS, "styles": SUBJECTS["styles"] | own.pop("styles", {}), "subject": own}
SIZE = {"person": (896, 1536), "bust": (1024, 1024), "animal": (1280, 1024), "thing": (1280, 1024)}


def upper(text):
    return text[:1].upper() + text[1:]


def words(name, what, *, same_person=False):
    subject, frame = SUBJECTS["subject"][name], SUBJECTS["frame"]
    style = SUBJECTS["styles"][subject["style"]]
    kind = subject["kind"]
    if kind in ("animal", "thing"):
        return f"{style} {subject['is']}. {frame[kind]} {frame['ground']}"
    if kind == "bust":
        if what == "figure":
            return f"{style} {upper(subject['face'])}. {subject['figure']} {frame['ground']}"
        return (
            f"{style} {upper(subject['face'])}. Head and neck only, seen exactly from the front at eye height, "
            f"the face filling two thirds of the height of the picture, centred. {frame['ground']}"
        )
    if what == "close":
        lead = "The same person as in the picture, with exactly the same face, hair and clothes, now seen from near: "
        return f"{style} {lead}{subject['face']}. {upper(subject.get('near', 'wearing ' + subject['wear']))}. {frame['close']} {frame['ground']}"
    if what == "head":
        lead = "Close-up portrait of the same person as in the picture, with the same face: " if same_person else "Portrait: "
        return f"{style} {lead}{subject['face']}. {frame['head']} {frame['ground']}"
    lead = "The same person as in the picture, with the same face and hair, now shown whole: " if same_person else ""
    return f"{style} {upper(lead + subject['face'])}. Wearing {subject['wear']}. {frame['figure']} {frame['ground']}"


def size(name, what):
    return (1024, 1024) if what in ("head", "close") else SIZE[SUBJECTS["subject"][name]["kind"]]


def zimage(text, wide, high, seeds, prefix):
    g = Graph()
    model = g("UNETLoader", unet_name="z_image_turbo_int8_convrot.safetensors", weight_dtype="default")
    model = g("ModelSamplingAuraFlow", model=model, shift=3.0)
    clip = g("CLIPLoader", clip_name="qwen_3_4b_fp8_mixed.safetensors", type="lumina2", device="default")
    vae = g("VAELoader", vae_name="ae.safetensors")
    positive = g("CLIPTextEncode", text=text, clip=clip)
    negative = g("ConditioningZeroOut", conditioning=positive)
    empty = g("EmptySD3LatentImage", width=wide, height=high, batch_size=1)
    for seed in seeds:
        latent = g(
            "KSampler", model=model, seed=seed, steps=8, cfg=1.0, sampler_name="res_multistep", scheduler="simple",
            positive=positive, negative=negative, latent_image=empty, denoise=1.0,
        )  # fmt: skip
        g("SaveImage", images=g("VAEDecode", samples=latent, vae=vae), filename_prefix=f"{prefix}-{seed}")
    return g


def klein(text, wide, high, seeds, prefix, models=()):
    """`models`: names of pictures in ComfyUI's input folder that the new one is to follow."""
    g = Graph()
    model = g("UNETLoader", unet_name="flux-2-klein-4b-fp8.safetensors", weight_dtype="default")
    clip = g("CLIPLoader", clip_name="qwen_3_4b_fp8_mixed.safetensors", type="flux2", device="default")
    vae = g("VAELoader", vae_name="flux2-vae.safetensors")
    positive = g("CLIPTextEncode", text=text, clip=clip)
    negative = g("ConditioningZeroOut", conditioning=positive)
    for name in models:
        picture = g("LoadImage", image=name)
        latent = g("VAEEncode", pixels=picture, vae=vae)
        positive = g("ReferenceLatent", conditioning=positive, latent=latent)
        negative = g("ReferenceLatent", conditioning=negative, latent=latent)
    empty = g("EmptyFlux2LatentImage", width=wide, height=high, batch_size=1)
    guide = g("CFGGuider", model=model, positive=positive, negative=negative, cfg=1.0)
    for seed in seeds:
        latent = g(
            "SamplerCustomAdvanced", noise=g("RandomNoise", noise_seed=seed), guider=guide,
            sampler=g("KSamplerSelect", sampler_name="euler"),
            sigmas=g("Flux2Scheduler", steps=4, width=wide, height=high), latent_image=empty,
        )  # fmt: skip
        g("SaveImage", images=g("VAEDecode", samples=latent, vae=vae), filename_prefix=f"{prefix}-{seed}")
    return g


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("do", choices=("draw", "close", "head", "figure", "words"))
    parser.add_argument("subjects", nargs="*")
    parser.add_argument("--with", dest="model", default="zimage", choices=("zimage", "klein"))
    parser.add_argument("--what", default="figure,head")
    parser.add_argument("--seeds", default="1,2,3")
    parser.add_argument("--from", dest="picks", type=Path)
    parser.add_argument("--minutes", type=float, default=13.0)
    parser.add_argument("--card-gb", type=float, default=6.3)
    a = parser.parse_args()
    began = time.time()
    seeds = [int(s) for s in a.seeds.split(",")]
    names = a.subjects or list(SUBJECTS["subject"])
    people = [n for n in names if SUBJECTS["subject"][n]["kind"] in ("person", "bust")]
    tasks = []
    if a.do in ("draw", "words"):
        for what in a.what.split(","):
            for name in names if what == "figure" else people:
                text = words(name, what)
                make = {"zimage": zimage, "klein": klein}[a.model]
                tasks.append((f"{name}-{what}", make(text, *size(name, what), seeds, f"pictures/{name}-{what}-{a.model}"), text))
    else:
        other = "head" if a.do == "figure" else "figure"
        picks = tomllib.loads(a.picks.read_text())
        for name in people:
            if a.do == "close" and SUBJECTS["subject"][name]["kind"] == "bust":
                continue
            if name not in picks or other not in picks[name]:
                continue
            source = Path(picks[name][other])
            shutil.copy(source if source.is_absolute() else ROOT / "out/pictures" / source, ROOT / "in" / f"{name}-{other}.png")
            text = words(name, a.do, same_person=True)
            graph = klein(text, *size(name, a.do), seeds, f"pictures/{name}-{a.do}-from-{other}", [f"{name}-{other}.png"])
            tasks.append((f"{name}-{a.do}", graph, text))
    if a.do == "words":
        for label, _, text in tasks:
            print(f"{label}\n  {text}\n")
        return
    with Comfy(card_gb=a.card_gb) as comfy:
        print(f"started after {time.time() - began:.0f} s", flush=True)
        for label, graph, _ in tasks:
            if time.time() - began > a.minutes * 60:
                print("out of time before", label, flush=True)
                break
            start = time.time()
            try:
                files = comfy.run(graph)
                print(f"{label}: {len(files)} in {time.time() - start:.1f} s", flush=True)
            except RuntimeError as error:
                print(f"{label}: {error}", flush=True)
                if comfy.server.poll() is not None:
                    raise SystemExit(75) from None


if __name__ == "__main__":
    main()
