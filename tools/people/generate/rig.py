"""Bones and weights for a mesh, by SkinTokens (MIT, VAST-AI and Tsinghua), an autoregressive model that writes a skeleton and then what each
bone moves.

    python3 rig.py figure.glb ... --as person|animal [--out <folder>] [--fingers] [--hangs] [--seeds 1,2,3]

A `person` gets the 22 bones of a VRM body (52 with `--fingers`): their number, names and order are laid down here and the model only says
where they are, so every person comes out with the same names, as a VRM 1 that `palladion.figures` writes a whole card for. `--hangs` lets it
add bones for braids, coat tails and what else hangs. An `animal` gets the bones that the model thinks right, without names.
The mesh faces +z with y up, as glTF has it, arms a little away from the body. `SKINTOKENS`: its checkout with its weights (~/pbw/skintokens).
"""

from __future__ import annotations

import argparse
import os
import sys
import time
import types
from pathlib import Path

import numpy as np
import torch
import torch.nn.functional as F

import glb

ROOT = Path(os.environ.get("SKINTOKENS", Path.home() / "pbw/skintokens"))
CHECKPOINT = "experiments/articulation_xl_quantization_256_token_4/grpo_1400.ckpt"

SIDES = ("left", "right")
_LIMBS = {
    "arm": ("Shoulder", "UpperArm", "LowerArm", "Hand"),
    "leg": ("UpperLeg", "LowerLeg", "Foot", "Toes"),
}
#: The order in which the model was taught a VRM's bones: (VRM's name, what it hangs from).
BODY = [("hips", None), ("spine", "hips"), ("chest", "spine"), ("upperChest", "chest"), ("neck", "upperChest"), ("head", "neck")]
for part, above in (("arm", "upperChest"), ("leg", "hips")):
    for s in SIDES:
        up = above
        for n in _LIMBS[part]:
            BODY.append((s + n, up))
            up = s + n
HANDS = []
for s, fingers in (("left", ("Thumb", "Index", "Middle", "Ring", "Little")), ("right", ("Index", "Thumb", "Middle", "Ring", "Little"))):
    for f in fingers:
        up = s + "Hand"
        for n in ("Metacarpal", "Proximal", "Distal") if f == "Thumb" else ("Proximal", "Intermediate", "Distal"):
            HANDS.append((s + f + n, up))
            up = s + f + n


def attention(q, k, v, *_, **__):
    """What flash-attn does, by torch itself: batch, tokens, heads, width."""
    return F.scaled_dot_product_attention(q.transpose(1, 2), k.transpose(1, 2), v.transpose(1, 2)).transpose(1, 2), None


def load(device):
    sys.modules["flash_attn_interface"] = types.ModuleType("flash_attn_interface")
    sys.modules["flash_attn_interface"].flash_attn_func = attention
    import transformers

    made = transformers.AutoModelForCausalLM.from_config
    transformers.AutoModelForCausalLM.from_config = lambda config, **more: made(config, **{**more, "attn_implementation": "sdpa"})
    of = torch.load
    torch.load = lambda *a, **k: of(*a, **{**k, "weights_only": True})  # these files hold tensors and plain settings alone
    if device == "cpu":  # it asks for the card's name as it is loaded
        torch.cuda.get_device_name = lambda *_: "none"
    os.chdir(ROOT)
    sys.path.insert(0, str(ROOT))
    from src.model.tokenrig import TokenRig

    del sys.modules["flash_attn_interface"]  # transformers would take it for the real one
    model = TokenRig.load_from_system_checkpoint(checkpoint_path=CHECKPOINT)
    return model.to(device).eval()


class Script:
    """Which tokens may come next. A person's skeleton is known but for the places; an animal's follows the model's own grammar."""

    def __init__(self, tokenizer, last, per_bone, person, fingers, hangs):
        self.t, self.last, self.per_bone, self.free = tokenizer, last, per_bone, not person or hangs
        self.places = list(range(tokenizer.num_discrete))
        self.plan, self.names = [], []
        if not person:
            return
        # Each entry: a token that is laid down, "place" (free), or ("of", joint, axis): the place of an earlier one again.
        rows = [("body", BODY)] + ([("hand", HANDS)] if fingers else [])
        previous = None
        for part, bones in rows:
            self.plan.append(tokenizer.parts_token_id[part])
            for name, above in bones:
                if above is not None and above != previous:
                    self.plan += [tokenizer.token_id_branch] + [("of", self.names.index(above), c) for c in range(3)]
                self.names.append(name)
                self.plan += [("place", len(self.names) - 1, c) for c in range(3)]
                previous = name
        self.where = {(e[1], e[2]): i for i, e in enumerate(self.plan) if isinstance(e, tuple) and e[0] == "place"}

    def next(self, said):
        """`said`: the tokens after the class."""
        n = len(said)
        if n < len(self.plan):
            e = self.plan[n]
            if not isinstance(e, tuple):
                return [e]
            return self.places if e[0] == "place" else [int(said[self.where[e[1], e[2]]])]
        if self.plan and (n == len(self.plan) or not self.free):
            return [self.t.eos] + ([self.t.token_id_spring] if self.free else [])
        return self.t.next_posible_token(np.array([self.t.bos, self.t.token_id_cls_none, *said]))


def rigged(model, points, faces, *, person, fingers=False, hangs=False, seed=1, beams=10, samples=54_000):
    """`points` with z up, facing -y. Returns names, parents, joints, weights of the points, how sure the model was."""
    from src.model.tokenrig import decode, encode_mesh_cond
    from src.rig_package.utils import sample_vertex_groups
    from transformers import LogitsProcessor, LogitsProcessorList, set_seed

    set_seed(seed)
    device, t = next(model.parameters()).device, model.tokenizer
    middle, half = (points.min(0) + points.max(0)) / 2, np.ptp(points, 0).max() / 2
    v = (points - middle) / half
    fn = np.cross(v[faces[:, 1]] - v[faces[:, 0]], v[faces[:, 2]] - v[faces[:, 0]])
    fn /= np.maximum(np.linalg.norm(fn, axis=1, keepdims=True), 1e-20)
    at, normal, _ = sample_vertex_groups(vertices=v, faces=faces, num_samples=samples, num_vertex_samples=min(16_384, samples // 3), vertex_normals=glb.normals_of(v, faces), face_normals=fn, vertex_groups=None, face_mask=None, shuffle=True, same=True)
    at, normal = at.reshape(-1, 3), normal.reshape(-1, 3)
    P, N = (torch.from_numpy(a.astype(np.float32)).to(device) for a in (at, normal))
    script = Script(t, model.eos, model.tokens_per_skin, person, fingers, hangs)
    first = [t.bos, t.cls_token_id.get(os.environ.get("RIG_CLASS", "vroid" if person else "articulation"), t.token_id_cls_none)]

    clock = [time.time()]

    def tick(what):
        if os.environ.get("RIG_SAY"):
            if device.type == "cuda":
                torch.cuda.synchronize()
            print(f"  {what}: {time.time() - clock[0]:.1f} s", flush=True)
            clock[0] = time.time()

    class Said(LogitsProcessor):
        steps = 0

        def __call__(self, ids, scores):
            self.steps += 1
            if self.steps % 100 == 0:
                tick(f"{self.steps} tokens")
            out = torch.full_like(scores, float("-inf"))
            for i, row in enumerate(ids.tolist()):
                if t.eos in row:
                    stop = row.index(t.eos)
                    bones = len(script.names) if not script.free else t.bones_in_sequence(np.array(first + row[: stop + 1]))
                    done = len(row) - stop - 1 >= bones * model.tokens_per_skin
                    allowed = [model.eos] if done else slice(t.vocab_size, model.eos)
                else:
                    allowed = script.next(row)
                out[i, allowed] = scores[i, allowed]
            return out

    with torch.no_grad(), torch.autocast(device_type=device.type, dtype=torch.bfloat16):
        cond = torch.cat([P, N], -1)[None]
        _, latents = model.vae.model._encode(x=None, cond=cond, num_tokens=model.tokens_per_skin, cond_tokens=model.tokens_skin_cond, return_z=False)
        seen = encode_mesh_cond(model.mesh_encoder, model.output_proj, model.tokens_skin_cond, {"vertices": P, "normals": N})
        tick("seen")
        start = torch.tensor([first], device=device)
        embedded = torch.cat([seen, model.transformer.get_input_embeddings()(start)], 1)
        said = model.transformer.generate(
            inputs_embeds=embedded, bos_token_id=t.bos, eos_token_id=model.eos, pad_token_id=t.pad, logits_processor=LogitsProcessorList([Said()]),
            max_length=2048, top_k=5, top_p=0.95, temperature=1.0, repetition_penalty=1.0 if person else 2.0, num_return_sequences=1, num_beams=beams, do_sample=True,
            return_dict_in_generate=True, output_scores=True,
        )  # fmt: skip
        tick("said")
        ids = torch.cat([start[0], said.sequences[0]])
        made = decode(cond=cond[0], cond_latents=latents[0], inputs_ids=ids, tokenizer=t, tokens_per_skin=model.tokens_per_skin, vae=model.vae)
    tick("weights")
    if os.environ.get("RIG_SAY"):
        print("  " + str(ids.tolist()))
    if made["skin_pred"] is None:
        raise RuntimeError("the model did not finish its weights")
    from scipy.spatial import cKDTree

    skin = made["skin_pred"].float().cpu().numpy()
    far, near = cKDTree(at).query(v, k=8)
    share = 1 / (far + 1e-6)
    weights = np.einsum("nk,nkj->nj", share / share.sum(1, keepdims=True), skin[near])
    skeleton = made["detokenize_output"]
    names = list(script.names) + [f"hang {i}" if person else f"bone {i}" for i in range(len(script.names), len(skeleton.joints))]
    parents = list(skeleton.parents)
    if person:  # by name, not by who lies nearest
        of = {n: i for i, n in enumerate(names)}
        for i, (_, above) in enumerate(BODY + (HANDS if fingers else [])):
            parents[i] = -1 if above is None else of[above]
    sure = float(said.sequences_scores[0]) if getattr(said, "sequences_scores", None) is not None else 0.0
    return names, parents, np.asarray(skeleton.joints) * half + middle, np.clip(weights, 0, None), sure


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", nargs="+", type=Path)
    parser.add_argument("--as", dest="kind", choices=("person", "animal"), required=True)
    parser.add_argument("--out", type=Path, default=Path.home() / "pbw/out/rigged")
    parser.add_argument("--fingers", action="store_true")
    parser.add_argument("--hangs", action="store_true")
    parser.add_argument("--seeds", default="1")
    parser.add_argument("--beams", type=int, default=10)
    parser.add_argument("--samples", type=int, default=54_000)
    parser.add_argument("--card-gb", type=float, default=None)
    a = parser.parse_args()
    files, out = [f.resolve() for f in a.files], a.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    device = "cuda" if torch.cuda.is_available() else "cpu"
    if a.card_gb and device == "cuda":
        torch.cuda.set_per_process_memory_fraction(a.card_gb / 22.5)
    began = time.time()
    model = load(device)
    print(f"loaded in {time.time() - began:.0f} s", flush=True)
    to_z_up = np.array([[1.0, 0, 0], [0, 0, -1], [0, 1, 0]])
    for file in files:
        source = glb.Glb(file)
        points, faces, normals, uv = source.mesh()
        whole, of = np.unique(np.round(points * 1e5).astype(np.int64), axis=0, return_inverse=True)
        of = of.ravel()
        first = np.zeros(len(whole), int)
        first[of[::-1]] = np.arange(len(points))[::-1]
        welded = of[faces]
        welded = welded[(welded[:, 0] != welded[:, 1]) & (welded[:, 1] != welded[:, 2]) & (welded[:, 2] != welded[:, 0])]
        for seed in map(int, a.seeds.split(",")):
            start = time.time()
            try:
                names, parents, joints, weights, sure = rigged(model, points[first] @ to_z_up.T, welded, person=a.kind == "person", fingers=a.fingers, hangs=a.hangs, seed=seed, beams=a.beams, samples=a.samples)
            except (RuntimeError, torch.OutOfMemoryError, ValueError) as error:
                print(f"{file.stem} seed {seed}: {error}", flush=True)
                continue
            human = {n: i for i, n in enumerate(names) if not n.startswith("hang")} if a.kind == "person" else None
            name = file.stem.replace("_00001_", "") + (f"-s{seed}" if "," in a.seeds else "")
            glb.write(out / f"{name}.glb", points, faces, uv, source=source, normals=normals, name=name, human=human, bones={"names": names, "parents": parents, "joints": joints @ to_z_up, "weights": weights[of]})
            peak = torch.cuda.max_memory_allocated() / 1e9 if device == "cuda" else 0
            print(f"{name}: {len(names)} bones in {time.time() - start:.1f} s, score {sure:.3f}, at most {peak:.1f} GB of the card", flush=True)


if __name__ == "__main__":
    main()
