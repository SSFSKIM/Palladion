"""Bones and weights for a mesh, by SkinTokens (MIT), an autoregressive model that writes a skeleton and then what each bone moves.

    python rig.py <checkout> <mesh.glb> <out.glb> '{"body": "person", "fingers": false, "hangs": false, "seed": 1, "card_gb": 0}'

A ``person`` gets the 22 bones of a VRM body (52 with ``fingers``): their number, names and order are laid down here and
the model only says where they are, so every person comes out with the same names. ``hangs`` lets it add bones for
braids, coat tails and what else hangs. An ``animal`` gets the bones that the model thinks right, without names.
The mesh faces +z with y up, as glTF has it, arms a little away from the body. An animal may face anywhere: it is asked
for along its length both ways, too, and the model's own score picks.
"""

from __future__ import annotations

import json
import os
import sys
import time
import types
from pathlib import Path

import numpy as np
import torch
import torch.nn.functional as F

from bones import Solid, normals_of, welded
from skeleton import Script, fingers_in_order, headings

CHECKPOINT = "experiments/articulation_xl_quantization_256_token_4/grpo_1400.ckpt"
BEAMS, SAMPLES = 5, 54_000
SEEDS, BARE = 3, 0.05  # its score doesn't tell a skeleton that leaves the skin bare from a good one: such a one doesn't count, and the next seed is asked

def attention(q, k, v, *_, **__):
    """What flash-attn does, by torch itself: batch, tokens, heads, width."""
    return F.scaled_dot_product_attention(q.transpose(1, 2), k.transpose(1, 2), v.transpose(1, 2)).transpose(1, 2), None


def load(root, device):
    sys.modules["flash_attn_interface"] = types.ModuleType("flash_attn_interface")
    sys.modules["flash_attn_interface"].flash_attn_func = attention
    import transformers

    made = transformers.AutoModelForCausalLM.from_config
    transformers.AutoModelForCausalLM.from_config = lambda config, **more: made(config, **{**more, "attn_implementation": "sdpa"})
    of = torch.load
    torch.load = lambda *a, **k: of(*a, **{**k, "weights_only": True})  # these files hold tensors and plain settings alone
    if device == "cpu":  # it asks for the card's name as it is loaded
        torch.cuda.get_device_name = lambda *_: "none"
    os.chdir(root)
    sys.path.insert(0, str(root))
    from src.model.tokenrig import TokenRig

    del sys.modules["flash_attn_interface"]  # transformers would take it for the real one
    model = TokenRig.load_from_system_checkpoint(checkpoint_path=CHECKPOINT)
    return model.to(device).eval()


def rigged(model, points, faces, *, person, fingers=False, hangs=False, seed=1, beams=BEAMS, samples=SAMPLES):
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
    at, normal, _ = sample_vertex_groups(vertices=v, faces=faces, num_samples=samples, num_vertex_samples=min(16_384, samples // 3), vertex_normals=normals_of(v, faces), face_normals=fn, vertex_groups=None, face_mask=None, shuffle=True, same=True)
    at, normal = at.reshape(-1, 3), normal.reshape(-1, 3)
    P, N = (torch.from_numpy(a.astype(np.float32)).to(device) for a in (at, normal))
    script = Script(t, person, fingers, hangs)
    first = [t.bos, t.cls_token_id["articulation"]]  # what it was taught of rigged models at large; of "vroid" it finds no spine

    class Said(LogitsProcessor):
        def __call__(self, ids, scores):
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
        start = torch.tensor([first], device=device)
        embedded = torch.cat([seen, model.transformer.get_input_embeddings()(start)], 1)
        said = model.transformer.generate(
            inputs_embeds=embedded, bos_token_id=t.bos, eos_token_id=model.eos, pad_token_id=t.pad, logits_processor=LogitsProcessorList([Said()]),
            max_length=2048, top_k=5, top_p=0.95, temperature=1.0, num_return_sequences=1, num_beams=beams, do_sample=True,
            return_dict_in_generate=True, output_scores=True,
        )  # fmt: skip
        ids = torch.cat([start[0], said.sequences[0]])
        made = decode(cond=cond[0], cond_latents=latents[0], inputs_ids=ids, tokenizer=t, tokens_per_skin=model.tokens_per_skin, vae=model.vae)
    if made["skin_pred"] is None:
        raise RuntimeError("the model did not finish its weights")
    from scipy.spatial import cKDTree

    skin = made["skin_pred"].float().cpu().numpy()
    far, near = cKDTree(at).query(v, k=8)
    share = 1 / (far + 1e-6)
    weights = np.einsum("nk,nkj->nj", share / share.sum(1, keepdims=True), skin[near])
    skeleton = made["detokenize_output"]
    joints = np.asarray(skeleton.joints)
    names = list(script.names) + [f"hang {i}" if person else f"bone {i}" for i in range(len(script.names), len(joints))]
    parents = script.parents + list(skeleton.parents)[len(script.parents):]  # as laid down, not by who lies nearest
    if person and fingers:
        order = fingers_in_order(names, joints)
        joints, weights = joints[order], weights[:, order]
    sure = float(said.sequences_scores[0]) if getattr(said, "sequences_scores", None) is not None else 0.0
    return names, parents, joints * half + middle, np.clip(weights, 0, None), sure


def main(root: str, source: str, out: str, told: str) -> None:
    told = json.loads(told)
    device = "cuda" if torch.cuda.is_available() else "cpu"
    if told["card_gb"] and device == "cuda":
        torch.cuda.set_per_process_memory_fraction(min(1.0, told["card_gb"] * 2**30 / torch.cuda.get_device_properties(0).total_memory))
    solid = Solid(Path(source).read_bytes())
    out = Path(out).resolve()
    began = time.time()
    model = load(Path(root).resolve(), device)
    print(f"loaded in {time.time() - began:.0f} s", flush=True)
    to_z_up = np.array([[1.0, 0, 0], [0, 0, -1], [0, 1, 0]])
    points, faces, of = welded(solid.points, solid.faces)
    person = told["body"] == "person"
    points = points @ to_z_up.T
    best, why = None, "it said nothing"
    for seed in range(told["seed"], told["seed"] + SEEDS):
        for angle in [0.0] if person else headings(points):
            turn = np.array([[np.cos(angle), -np.sin(angle), 0], [np.sin(angle), np.cos(angle), 0], [0, 0, 1]])
            try:
                names, parents, joints, weights, sure = rigged(model, points @ turn.T, faces, person=person, fingers=told["fingers"],
                                                               hangs=told["hangs"], seed=seed % 2**32)
            except (RuntimeError, ValueError) as e:  # a skeleton without an end; torch's own want of memory is a RuntimeError, too
                print(f"turned {np.degrees(angle):.0f}, seed {seed}: {str(e)[:200]}", flush=True)
                why = str(e)
                continue
            bare = float((weights.sum(1) < 0.05).mean())
            print(f"turned {np.degrees(angle):.0f}, seed {seed}: {len(names)} bones, score {sure:.3f}, {bare:.1%} of the points without a bone, "
                  f"{time.time() - began:.0f} s", flush=True)
            if bare > BARE:
                why = f"{bare:.0%} of the points go with no bone"
            elif best is None or sure > best[-1]:
                best = names, parents, joints @ turn, weights, sure
        if best is not None:
            break
    if best is None:
        raise RuntimeError(f"the model found no skeleton: {why[:300]}")
    names, parents, joints, weights, sure = best
    human = {n: i for i, n in enumerate(names) if not n.startswith("hang")} if person else None
    out.write_bytes(solid.boned(names, parents, joints @ to_z_up, weights[of], human))
    print(f"{len(names)} bones in {time.time() - began:.0f} s, score {sure:.3f}", flush=True)


if __name__ == "__main__":
    main(*sys.argv[1:])
