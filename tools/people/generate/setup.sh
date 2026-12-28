#!/bin/bash
# What `pictures.py`, `stance.py` and `meshes.py` need on a machine with an NVIDIA card, into $PBW (default ~/pbw): ComfyUI 0.50 in comfy/, its venv/, 19 GB of
# models in m/. Run under a CUDA 13 driver; twenty minutes, most of it loading. `face_anew.py` also wants `apart.py` and `repaint.py` of tools/things
# (branch scratch/things-by-words) in gen-things/, and PRISM-Flux as `apart.py` says. Its addresses are those that were used; written down afterwards, it has not run as one script.
set -e
mkdir -p "${PBW:=$HOME/pbw}"; cd "$PBW"; H=https://huggingface.co; mkdir -p in out tmp log m/{background_removal,clip_vision,diffusion_models,geometry_estimation,text_encoders,vae}
g() { [ -s "m/$1" ] || { curl -fLsS --retry 5 -o "m/$1.part" "$H/$2" && mv "m/$1.part" "m/$1"; }; ls -la "m/$1"; }
[ -d comfy ] || git clone -q --depth 1 --branch v0.50.0 https://github.com/Comfy-Org/ComfyUI comfy
g diffusion_models/flux-2-klein-4b-fp8.safetensors black-forest-labs/FLUX.2-klein-4b-fp8/resolve/main/flux-2-klein-4b-fp8.safetensors
g text_encoders/qwen_3_4b_fp8_mixed.safetensors Comfy-Org/z_image_turbo/resolve/main/split_files/text_encoders/qwen_3_4b_fp8_mixed.safetensors
g vae/flux2-vae.safetensors Comfy-Org/flux2-klein-4B/resolve/main/split_files/vae/flux2-vae.safetensors
g diffusion_models/pixal3d_int8_convrot.safetensors Comfy-Org/Pixal3D/resolve/main/diffusion_models/pixal3d_int8_convrot.safetensors
g clip_vision/dino_v3_L_naf_fp32.safetensors Comfy-Org/Pixal3D/resolve/main/clip_vision/dino_v3_L_naf_fp32.safetensors
g vae/trellis_2_shape_vae_bf16.safetensors Comfy-Org/TRELLIS.2/resolve/main/vae/trellis_2_shape_vae_bf16.safetensors
g vae/trellis_2_texture_vae_bf16.safetensors Comfy-Org/TRELLIS.2/resolve/main/vae/trellis_2_texture_vae_bf16.safetensors
g background_removal/birefnet.safetensors Comfy-Org/BiRefNet/resolve/main/background_removal/birefnet.safetensors
[ -x venv/bin/python ] || uv venv -q -p 3.12 venv
uv pip install -q -p venv/bin/python -r comfy/requirements.txt
venv/bin/python -c 'import torch; print(torch.__version__, torch.cuda.is_available())'
