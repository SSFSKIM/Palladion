"""A picture taken apart: colour without light, normals, how rough, how deep, by PRISM-Flux (Apache-2.0).
    python3 apart.py out-folder picture.png ... [--size 1024x576] [--steps 20]
"""
import argparse
import sys
import time
from pathlib import Path

import numpy as np
import torch
from PIL import Image

P = Path.home() / "pbw/prism"
sys.path[:0] = [str(P / "repo"), str(P / "site")]  # run by `python3 -I`: nothing of the folder it is started in is read
from diffsynth.pipelines.flux2_prism import Flux2PRISMPipeline  # noqa: E402

a = argparse.ArgumentParser()
a.add_argument("out", type=Path), a.add_argument("pictures", nargs="+", type=Path), a.add_argument("--size", default="1024x576"), a.add_argument("--steps", type=int, default=20)
a = a.parse_args()
w, h = map(int, a.size.split("x"))
t = time.time()
pipe = Flux2PRISMPipeline.from_pretrained(str(P / "w"), device="cuda", torch_dtype=torch.bfloat16, cpu_offload=True)
print(f"loaded {time.time() - t:.0f} s", flush=True)
a.out.mkdir(parents=True, exist_ok=True)
for f in a.pictures:
    t = time.time()
    out = pipe(prompt="", cond_images={"rgb": Image.open(f).convert("RGB").resize((w, h), Image.LANCZOS)}, width=w, height=h, num_inference_steps=a.steps, cfg_scale=1.0, seed=42)
    name = f.stem.split("_0")[0]
    for m, im in out["images"].items():
        im.save(a.out / f"{name}-{m}.png")
    print(name, f"{time.time() - t:.1f} s", torch.cuda.max_memory_allocated() / 1e9, flush=True)
