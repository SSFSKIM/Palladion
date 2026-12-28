"""In-betweens by the open video model (LTX-2.3), held to the paintings at their moments, every gap with time of its own: ltx.py wipe|girl [60] [keys] [gap=16] [seed=1]
-> guide/<shot>[_keys]_gap16/<a>__<b>/%02d.png, frame 0 the one painting and the last the other. A gap that comes twice is made once; one that is gone back over is the same one backwards."""
import sys, os, time, torch, numpy as np
from shots import *
from PIL import Image
torch.cuda.set_per_process_memory_fraction(float(os.environ.get("CARD", ".15")))
from ltx_pipelines import DistilledPipeline
from ltx_pipelines.utils.model_paths import ModelPaths
from ltx_pipelines.utils.types import ImageConditioningInput, OffloadMode
from ltx_core.quantization.fp8_cast import build_policy
shot, *more = sys.argv[1:]; only = "keys" in more; opt = dict(a.split("=") for a in more if "=" in a); seed, step = int(opt.get("seed", 1)), int(opt.get("gap", 16)); most = int(opt.get("most", 8))
box = dict(wipe=(0, 1024), girl=(640, 1536))[shot]; W, H = box[1] - box[0], 896; name = f"{shot}{'_keys' if only else ''}_gap{step}{'_s%d' % seed if seed != 1 else ''}{opt.get('tag', '')}"; out = f"{ROOT}/guide/{name}"; os.makedirs(f"{ROOT}/pad", exist_ok=True)
k = [n for _, n in keys(shot, not only)[0]]
if shot == "wipe": k = k[:7] + k[13:] if not only else [n for i, n in enumerate(k) if n not in k[:i]]  # the strokes there and back are the same gaps
k = k[:int(opt.get("first", len(k) - 1)) + 1]; pairs = list(zip(k, k[1:])); print(name, pairs, flush=True)
SAY = dict(wipe="A hand-painted animated feature film, gouache on paper, static locked-off camera. In a dark smithy lit orange by a glowing iron bar on the anvil, a big bearded blacksmith in a leather apron holds a grey rag and "
                "slowly wipes his sooty forearm with it, from the elbow down to the wrist, then lowers the rag at his side, bends his other arm to his chest and looks at it, and turns his head to the door, reaching out his hand. Slow, smooth, continuous motion, "
                "arms swing in arcs, the background does not move.",
           girl="A hand-painted animated feature film, gouache on paper, static locked-off camera. A small red-haired girl in a long linen dress runs barefoot in through the doorway of a dark smithy toward a zinc bucket of water, one leg swinging past the other, "
                "drops onto her knees and plunges both arms into the water, which splashes. Slow motion, smooth continuous movement, her dress swings, the background does not move.")[shot]
if "say" in opt: SAY = open(f"{ROOT}/tools/{opt['say']}.txt").read().strip()
def pad(n):
    p = f"{ROOT}/pad/{shot}_{n}.png"
    if not os.path.exists(p): a = np.asarray(Image.open(f"{ROOT}/comp/{n}.png").convert("RGB"))[:, box[0]:box[1]]; Image.fromarray(np.pad(a, ((16, 16), (0, 0), (0, 0)), mode="reflect")).save(p)
    return p
R = os.environ.get("MODELS", ROOT + "/models"); t0 = time.time(); ck = f"{R}/ltx23/ltx-2.3-22b-distilled-1.1.safetensors"
pipe = DistilledPipeline(model_paths=ModelPaths.from_monolith(ck, f"{R}/gemma3"), spatial_upsampler_path=f"{R}/ltx23/ltx-2.3-spatial-upscaler-x2-1.1.safetensors", loras=[], offload_mode=OffloadMode[os.environ.get("OFF", "CPU")], quantization=build_policy(ck))
at = 0
while at < len(pairs):  # a piece of the row at a time, with a gap more on either side, so that it goes through the paintings and doesn't stop at them
    lo, hi = max(0, at - 1), min(len(pairs), at + most - 1); hi = len(pairs) if len(pairs) - hi <= 1 else hi; todo = range(at, hi if hi == len(pairs) else hi - 1); names = k[lo:hi + 1]; n = (len(names) - 1) * step + 1
    if all(os.path.exists(f"{out}/{pairs[i][0]}__{pairs[i][1]}/{step:02d}.png") for i in todo): at = todo[-1] + 1; continue
    ims = [ImageConditioningInput.replace(pad(q), frame_idx=0, strength=1.0) if i == 0 else ImageConditioningInput.guide(pad(q), frame_idx=i * step, strength=1.0) for i, q in enumerate(names)]
    with torch.inference_mode():
        r = pipe(prompt=SAY, seed=seed, height=H, width=W, frame_rate=24.0, images=ims, num_frames=n); fr = []
        for c in (r.video if not torch.is_tensor(r.video) else [r.video]):
            for x in (c if c.dtype == torch.uint8 else (c.clamp(0, 1) * 255).round().byte()).cpu().numpy(): fr.append(x.transpose(1, 2, 0) if x.shape[0] == 3 else x)
    for i in todo:
        d = f"{out}/{pairs[i][0]}__{pairs[i][1]}"; os.makedirs(d, exist_ok=True)
        for j in range(step + 1): Image.fromarray(fr[(i - lo) * step + j][16:880]).save(f"{d}/{j:02d}.png", compress_level=1)
    print(names, len(fr), "frames", round(time.time() - t0, 1), "s", round(torch.cuda.max_memory_allocated() / 1e9, 1), "GB", flush=True); at = todo[-1] + 1
