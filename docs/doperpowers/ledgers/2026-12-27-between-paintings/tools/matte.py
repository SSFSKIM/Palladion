"""Cuts a figure out of its painting: matte/<name>.png. On the processor."""
import os, sys, numpy as np, torch
from PIL import Image
from shots import *
from transformers import AutoModelForImageSegmentation
torch.set_num_threads(8); torch.set_grad_enabled(False); os.makedirs(f"{ROOT}/matte", exist_ok=True)
m = AutoModelForImageSegmentation.from_pretrained("ZhengPeng7/BiRefNet", trust_remote_code=True).float().eval()
mean, std = torch.tensor([.485, .456, .406])[None, :, None, None], torch.tensor([.229, .224, .225])[None, :, None, None]
for n in dict.fromkeys(n for _, n in WIPE):
    p = f"{ROOT}/matte/{n}.png"
    if os.path.exists(p): continue
    im = Image.open(f"{ROOT}/comp/{n}.png").convert("RGB").crop((0, 0, 1024, 864)); x = torch.from_numpy(np.asarray(im.resize((1024, 1024), Image.LANCZOS)).copy()).permute(2, 0, 1)[None].float() / 255
    x = x ** .6  # a dark room
    y = m((x - mean) / std)[-1].sigmoid()[0, 0].numpy(); a = np.asarray(Image.fromarray((y * 255).astype(np.uint8)).resize((1024, 864), Image.LANCZOS)); Image.fromarray(np.pad(a, ((0, 0), (0, 512)))).save(p); print(n, a.mean(), flush=True)
