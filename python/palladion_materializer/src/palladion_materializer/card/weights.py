"""The models that we run ourselves: which files each needs, from where, under which licence, by their hash.

Both sides read this table. A model's name in a request is a key of ``MODELS``; the entry of what it made names these
hashes, so it says for ever what it was made with. A newer file is another row here, never another file under an old name.
"""

from __future__ import annotations

from typing import NamedTuple

HUB = "https://huggingface.co"


class File(NamedTuple):
    place: str  # under the folder on the machine
    url: str
    size: int
    sha256: str
    licence: str


def _hub(place: str, repository: str, commit: str, path: str, size: int, sha256: str, licence: str) -> File:
    return File(place, f"{HUB}/{repository}/resolve/{commit}/{path}", size, sha256, licence)


_KLEIN = "5b4408e59397a4a37ccb46afe426d8ed86379441"
_MARIGOLD = "c72066eab6d5d3b8d862a29a67b6d8cdc4d63941"
_PIXAL = "18e1dedea2294d98e81a74897e6e760fb268ac07"
_TRELLIS = "430a9d09b2416687018c8fe8edced2ad4858a439"
_SKIN = "79736cad0fd84de384d5eede659b4ebd24effe33"
_QWEN = "c1899de289a04d12100db370d81485cdf75e47ca"

FILES = {
    "flux-2-klein-4b": _hub(
        "models/diffusion_models/flux-2-klein-4b-fp8.safetensors", "black-forest-labs/FLUX.2-klein-4b-fp8", _KLEIN,
        "flux-2-klein-4b-fp8.safetensors", 4070624520,
        "97ed34fe0567e436200f2faee3939b88f2b5d99f8af2a4dc16532c4245c0ccb6", "Apache-2.0"),
    "qwen3-4b": _hub(
        "models/text_encoders/qwen_3_4b_fp8_mixed.safetensors", "Comfy-Org/Z-Image-Turbo",
        "6fc90a3b1b653e935a0d175e260736de25b84df5", "split_files/text_encoders/qwen_3_4b_fp8_mixed.safetensors", 5631994051,
        "72450b19758172c5a7273cf7de729d1c17e7f434a104a00167624cba94f68f15", "Apache-2.0"),
    "flux2-vae": _hub(
        "models/vae/flux2-vae.safetensors", "Comfy-Org/Flux-2-Klein-4B", "5b3abca5c0dc1ecd4eaf3340868d09063fc1c965",
        "split_files/vae/flux2-vae.safetensors", 336211292,
        "868fe7b343cc8f3a19dbcfcafbc3d5f888802be3f89bd81b65b3621a066ce8f3", "Apache-2.0"),
    # A model of pictures with what has learnt to take the light out of one, and a decoder of its own; its words were encoded once and for all.
    "qwen-image-edit-2509": _hub(
        "models/diffusion_models/qwen_image_edit_2509_int8_convrot.safetensors", "Comfy-Org/marigold-v2-0", _MARIGOLD,
        "diffusion_models/qwen_image_edit_2509_int8_convrot.safetensors", 20499083752, "638402843782296122f42f2ff557a63a9535c4fbc3f6978308042c8d0f4012b4", "Apache-2.0"),
    "marigold-v2-albedo": _hub(
        "models/loras/marigold_v2_albedo.safetensors", "Comfy-Org/marigold-v2-0", _MARIGOLD,
        "loras/marigold_v2_albedo.safetensors", 1703764632, "263ec11bb29625c5ec7b145ea2fbc9e8e7854ad4a229031e020e55d614e8e919", "Apache-2.0"),
    "marigold-v2-albedo-vae": _hub(
        "models/vae/marigold_v2_albedo_vae.safetensors", "Comfy-Org/marigold-v2-0", _MARIGOLD,
        "vae/marigold_v2_albedo_vae.safetensors", 253806278, "91524d3ecafcbb25ceea3d7a76b09581eb27664fb1ba09996db3da2b1f91563f", "Apache-2.0"),
    "marigold-v2-albedo-words": _hub(
        "models/embeddings/marigold_v2_albedo_conditioning.safetensors", "Comfy-Org/marigold-v2-0", _MARIGOLD,
        "embeddings/marigold_v2_albedo_conditioning.safetensors", 2573432, "f3d70cc7d4d37743e3f4da197b97a2d2847a8a172a50f86112642ecfa99834fd", "Apache-2.0"),
    "pixal3d": _hub(
        "models/diffusion_models/pixal3d_int8_convrot.safetensors", "Comfy-Org/Pixal3D", _PIXAL,
        "diffusion_models/pixal3d_int8_convrot.safetensors", 5584555824,
        "4621eac3b715484f79303c7152af641fe0b2b14f4d0e3d394fd6922d00f955ec", "MIT"),
    "dino-v3-l": _hub(
        "models/clip_vision/dino_v3_L_naf_fp32.safetensors", "Comfy-Org/Pixal3D", _PIXAL,
        "clip_vision/dino_v3_L_naf_fp32.safetensors", 1215214176,
        "4ad2ec4e0879a5b5b04cd97325cc37da954a7b6edca5170b86510f17f2b2290f", "DINOv3 License (Meta)"),
    "trellis-2-shape": _hub(
        "models/vae/trellis_2_shape_vae_bf16.safetensors", "Comfy-Org/TRELLIS.2", _TRELLIS,
        "vae/trellis_2_shape_vae_bf16.safetensors", 1095844024,
        "de0cb4949a76c59ee5c091a995a69bcc8c51d5aeda939f0c641a50d2a72341f4", "MIT"),
    "trellis-2-texture": _hub(
        "models/vae/trellis_2_texture_vae_bf16.safetensors", "Comfy-Org/TRELLIS.2", _TRELLIS,
        "vae/trellis_2_texture_vae_bf16.safetensors", 948461364,
        "714e5ebf094a610e12a8e3b5175c18a62f37f6ea4218acb6073644456b73ab0e", "MIT"),
    "birefnet": _hub(
        "models/background_removal/birefnet.safetensors", "Comfy-Org/BiRefNet", "884af709e9b795d89dafbf97f29c8d6a2386f5c6",
        "background_removal/birefnet.safetensors", 444473596,
        "9ab37426bf4de0567af6b5d21b16151357149139362e6e8992021b8ce356a154", "MIT"),
    "skintokens": _hub(
        "skintokens/experiments/articulation_xl_quantization_256_token_4/grpo_1400.ckpt", "VAST-AI/SkinTokens", _SKIN,
        "experiments/articulation_xl_quantization_256_token_4/grpo_1400.ckpt", 1131603979,
        "f4e4706a11cfb520cdde65156a0358545e4fbf8f36237aca01ea5e79d5cb5692", "MIT"),
    "skintokens-vae": _hub(
        "skintokens/experiments/skin_vae_2_10_32768/last.ckpt", "VAST-AI/SkinTokens", _SKIN,
        "experiments/skin_vae_2_10_32768/last.ckpt", 487311745,
        "4843f49e58afff88345806b94ca82e6cc9d8def6e7432e2853c677b154de0ed4", "MIT"),
    # What the rigger's transformer is shaped like; its weights are in the file above.
    "qwen3-0.6b-shape": _hub(
        "skintokens/models/Qwen3-0.6B/config.json", "Qwen/Qwen3-0.6B", _QWEN, "config.json", 726,
        "660db3b73d788119c04535e48cf9be5f55bc3100841a718637ae695b442f27dd", "Apache-2.0"),
    "qwen3-0.6b-saying": _hub(
        "skintokens/models/Qwen3-0.6B/generation_config.json", "Qwen/Qwen3-0.6B", _QWEN, "generation_config.json", 239,
        "2325da0f15bb848e018c5ae071b7943332e9f871d6b60e2ed22ca97d4cb993d2", "Apache-2.0"),
}


class Program(NamedTuple):
    folder: str
    url: str
    commit: str
    licence: str


PROGRAMS = {  # ComfyUI runs as a program beside ours, under its own licence
    "comfyui": Program("comfy", "https://github.com/Comfy-Org/ComfyUI", "908b255d84823bcd8449ce149bdd1ef3706a6490", "GPL-3.0"),
    "skintokens-code": Program("skintokens", "https://github.com/VAST-AI-Research/SkinTokens",
                               "273b691d35989d71cd17ff2895fdc735097b92d1", "MIT"),
}
PYTHON = "3.12"
UV = {  # by processor: what brings that Python where the machine has no uv
    "x86_64": ("https://github.com/astral-sh/uv/releases/download/0.13.13/uv-x86_64-unknown-linux-gnu.tar.gz",
               "f5721ccf97321af0b405ca7d615a830a332848e3dfb293bcd93e95c829ab37a9"),
}


class Model(NamedTuple):
    kind: str
    files: tuple[str, ...]
    program: str
    usual_s: int  # what a job takes on a card of 24 GB: the estimate
    most_s: int  # after which it is stopped


MODELS = {
    "flux-2-klein-4b": Model("image", ("flux-2-klein-4b", "qwen3-4b", "flux2-vae"), "comfyui", 12, 600),
    "marigold-v2-albedo": Model("image", ("qwen-image-edit-2509", "marigold-v2-albedo", "marigold-v2-albedo-vae", "marigold-v2-albedo-words"), "comfyui", 20, 600),
    "pixal3d": Model("mesh", ("pixal3d", "dino-v3-l", "trellis-2-shape", "trellis-2-texture", "birefnet"), "comfyui", 140, 1500),
    "skintokens": Model("skeleton", ("skintokens", "skintokens-vae", "qwen3-0.6b-shape", "qwen3-0.6b-saying"), "skintokens-code", 90, 3600),
}


def made_with(model: str) -> dict[str, str]:
    """What the entry of a result says of how it was made."""
    m = MODELS[model]
    return {m.program: PROGRAMS[m.program].commit, **{name: "sha256:" + FILES[name].sha256 for name in m.files}}
