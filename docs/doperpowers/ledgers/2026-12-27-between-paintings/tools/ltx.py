"""In-betweens by the open video model, held to the paintings at their moments: ltx.py wipe|girl fps [keys] [seed=] [slow=] -> out/<shot>_ltx<..>/"""
import sys, os, time, torch, numpy as np
from shots import *
from PIL import Image
torch.cuda.set_per_process_memory_fraction(float(os.environ.get("CARD", ".15")))
from ltx_pipelines import DistilledPipeline
from ltx_pipelines.utils.model_paths import ModelPaths
from ltx_pipelines.utils.types import ImageConditioningInput, OffloadMode
from ltx_core.quantization.fp8_cast import build_policy
shot, fps, *more = sys.argv[1:]; fps = int(fps); only = "keys" in more; opt = dict(a.split("=") for a in more if "=" in a)
seed, slow = int(opt.get("seed", 1)), float(opt.get("slow", 1))
box = dict(wipe=(0, 1024), girl=(640, 1536))[shot]; W, H = box[1] - box[0], 896
b = beats(shot, not only); end = SHOTS[shot][1]; gap = int(opt.get("gap", 0)); n = int(np.ceil((end * fps - 1) / 8)) * 8 + 1
if gap:  # in the clip's own time
    at_ = [0]
    for (_, p), (_, q) in zip(b, b[1:]): at_.append(at_[-1] + (gap if p != q else 8))
    n = at_[-1] + 1; clip = [(f, k) for f, (_, k) in zip(at_, b)]
name = f"{shot}_ltx{fps}{'_keys' if only else ''}{'_s%d' % seed if seed != 1 else ''}{'_slow%g' % slow if slow != 1 else ''}{'_gap%d' % gap if gap else ''}"; out = f"{ROOT}/out/{name}"; os.makedirs(out, exist_ok=True); os.makedirs(f"{ROOT}/pad", exist_ok=True)
ims = []; used = set()
for t, k in (clip if gap else b):
    f = t if gap else min(int(round(t * fps)), n - 1); p = f"{ROOT}/pad/{shot}_{k}.png"
    if f in used: continue
    used.add(f)
    if not os.path.exists(p):
        a = np.asarray(Image.open(f"{ROOT}/comp/{k}.png").convert("RGB"))[:, box[0]:box[1]]; Image.fromarray(np.pad(a, ((16, 16), (0, 0), (0, 0)), mode="reflect")).save(p)
    ims.append(ImageConditioningInput.replace(p, frame_idx=0, strength=1.0) if f == 0 else ImageConditioningInput.guide(p, frame_idx=f, strength=float(opt.get("strength", 1))))
SAY = dict(wipe="A hand-painted animated feature film, gouache on paper, static locked-off camera. In a dark smithy lit orange by a glowing iron bar on the anvil, a big bearded blacksmith in a leather apron holds a grey rag and "
                "slowly wipes his sooty forearm with it, stroke after stroke from the elbow down to the wrist, then lowers the rag, bends his arm to his chest, and turns his head to look toward the door, reaching out his hand. Smooth continuous motion, "
                "every brush stroke stays on the figure, the background does not move. No sound.",
           girl="A hand-painted animated feature film, gouache on paper, static locked-off camera. A small red-haired girl in a long linen dress runs barefoot in through the doorway of a dark smithy, takes two quick steps toward a zinc bucket of water, "
                "drops onto her knees and plunges both arms into the water, which splashes. Slow motion, smooth continuous movement, her dress swings, every brush stroke stays on the figure, the background does not move. No sound.")[shot]
R = os.path.expanduser("~/.local/share/c2-between"); t0 = time.time()
pipe = DistilledPipeline(model_paths=ModelPaths.from_monolith(f"{R}/ltx23/ltx-2.3-22b-distilled-1.1.safetensors", f"{R}/gemma3"), spatial_upsampler_path=f"{R}/ltx23/ltx-2.3-spatial-upscaler-x2-1.1.safetensors", loras=[],
                         offload_mode=OffloadMode[os.environ.get("OFF", "CPU")], quantization=build_policy(f"{R}/ltx23/ltx-2.3-22b-distilled-1.1.safetensors"))
print("ready", round(time.time() - t0, 1), n, "frames", len(ims), "keys", flush=True)
with torch.inference_mode():
    r = pipe(prompt=SAY, seed=seed, height=H, width=W, frame_rate=24.0 if gap else fps / slow, images=ims, num_frames=n)
    f = 0; whole = out + "/clip" if gap else out; os.makedirs(whole, exist_ok=True)
    for c in (r.video if not torch.is_tensor(r.video) else [r.video]):
        c = c if c.dtype == torch.uint8 else (c.clamp(0, 1) * 255).round().byte()
        for x in c.cpu().numpy():
            if x.shape[0] == 3: x = x.transpose(1, 2, 0)
            Image.fromarray(x[16:880]).save(f"{whole}/{f:04d}.png", compress_level=1); f += 1
if gap:
    for i, t in enumerate(np.arange(0, end, 1 / 60)):
        g = int(round(float(np.interp(t, [x for x, _ in b], at_)))); q = f"{out}/{i:04d}.png"
        if os.path.exists(q): os.remove(q)
        os.link(f"{whole}/{g:04d}.png", q)
print(name, f, "frames", round(time.time() - t0, 1), "s", round(torch.cuda.max_memory_allocated() / 1e9, 1), "GB")
