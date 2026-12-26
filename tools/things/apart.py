"""A picture taken apart: colour without light, normals and more, by PRISM-Flux (Apache-2.0; ~/pbw/prism: repo, w, site). Run with `python3 -I`.

    python3 -I apart.py out-folder picture.png ... [--size 1024x576] [--steps 20] [--what albedo,normal,...]

Its roughness is not to be trusted: a wet strawberry comes out rough.
"""
import argparse
import sys
import time
from pathlib import Path

HOME = Path.home() / "pbw/prism"
ALL = ("rgb", "albedo", "normal", "depth", "irradiance", "roughness", "metallic")


class Apart:
    def __init__(self):
        import torch
        sys.path[:0] = [str(HOME / "repo"), str(HOME / "site")]
        from diffsynth.pipelines.flux2_prism import Flux2PRISMPipeline
        self.pipe = Flux2PRISMPipeline.from_pretrained(str(HOME / "w"), device="cuda", torch_dtype=torch.bfloat16, cpu_offload=True)

    def __call__(self, picture, what=("albedo",), steps=20, size=None, seed=42):
        from PIL import Image
        w, h = size or picture.size
        picture = picture.convert("RGB")
        picture = picture if picture.size == (w, h) else picture.resize((w, h), Image.LANCZOS)
        return self.pipe(prompt="", cond_images={"rgb": picture}, target_modalities=what, width=w, height=h, num_inference_steps=steps, cfg_scale=1.0, seed=seed, progress_bar=False)["images"]


def main():
    import torch
    from PIL import Image
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("out", type=Path), a.add_argument("pictures", nargs="+", type=Path), a.add_argument("--size", default="1024x576"), a.add_argument("--steps", type=int, default=20), a.add_argument("--what", default=",".join(ALL))
    a = a.parse_args()
    t = time.time()
    apart = Apart()
    print(f"loaded {time.time() - t:.0f} s", flush=True)
    a.out.mkdir(parents=True, exist_ok=True)
    for f in a.pictures:
        t = time.time()
        torch.cuda.reset_peak_memory_stats()
        for m, im in apart(Image.open(f), tuple(a.what.split(",")), a.steps, tuple(map(int, a.size.split("x")))).items():
            im.save(a.out / f"{f.stem.split('_0')[0]}-{m}.png")
        print(f.stem, f"{time.time() - t:.1f} s, {torch.cuda.max_memory_allocated() / 1e9:.1f} GB", flush=True)


if __name__ == "__main__":
    main()
