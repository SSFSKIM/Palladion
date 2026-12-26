"""What angle of view MoGe-2 sees in pictures, in degrees across: `python3 angles.py picture.png ...`. It is how the constants of `figure.py` were
found; MoGe-2's weights are for non-commercial use since 2026-12-11, so nothing that makes figures calls it."""
import json
import shutil
import sys
import time
from pathlib import Path

from comfy import ROOT, Comfy, Graph

with Comfy(card_gb=2.8) as comfy:
    for p in map(Path, sys.argv[1:]):
        shutil.copy(p, ROOT / "in" / p.name)
        g = Graph()
        image = g("LoadImage", image=p.name)
        mask = g("RemoveBackground", image=image, resolution=1024, bg_removal_model=g("LoadBackgroundRemovalModel", bg_removal_name="birefnet.safetensors"))
        cut = g("ImageCropToMask", images=image, masks=mask, width=1024, height=1024, pad_factor=1.1, grow_mask=0, background="#000000")
        seen = g("MoGeInference", moge_model=g("LoadMoGeModel", model_name="moge_2_vitl_normal_fp16.safetensors"), image=cut,
                 resolution_level=9, fov_x_degrees=0.0, batch_size=1, force_projection=True, apply_mask=True, refine_steps=0)  # fmt: skip
        g("PreviewAny", source=g("MoGeGeometryToFOV", moge_geometry=seen, axis="horizontal", unit="degrees"))
        ticket = comfy._call("/prompt", {"prompt": dict(g)})["prompt_id"]
        while not (done := comfy._call(f"/history/{ticket}").get(ticket)):
            time.sleep(.2)
        print(p.stem, json.dumps([o.get("text") for o in done["outputs"].values()]) if done["status"]["status_str"] == "success" else str(done["status"]["messages"])[-600:], flush=True)
