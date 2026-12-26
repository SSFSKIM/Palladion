"""Meshes with colours from pictures, by TRELLIS.2 or its kin Pixal3D (both MIT), inside ComfyUI.

    python3 meshes.py picture.png ... [--with pixal3d|trellis] [--seeds 1] [--triangles 60000] [--texture 2048]

For `bear-figure.png` it writes to ~/pbw/out/meshes/:
    bear-figure-pixal3d-1.glb          what a film uses: base colour, metal and roughness, normals of the dense one
    bear-figure-pixal3d-1-dense.glb    the closed surface with about a million triangles and no colours
glTF's own space: y up, facing +z, the longest side 1. Pixal3D keeps to the picture's pixels, TRELLIS.2 to its sense.
"""

from __future__ import annotations

import argparse
import shutil
import time
from pathlib import Path

from comfy import ROOT, Comfy, Graph


def conditioned(g, picture, kind, fov=None):
    """The picture cut out of its ground, seen by the image encoder; with it the shape VAE."""
    image = g("LoadImage", image=picture)
    mask = g("RemoveBackground", image=image, resolution=1024, bg_removal_model=g("LoadBackgroundRemovalModel", bg_removal_name="birefnet.safetensors"))
    cut = g("ImageCropToMask", images=image, masks=mask, width=1024, height=1024, pad_factor=1.1 if kind == "pixal3d" else 1.0, grow_mask=0, background="#000000")
    eye = g("CLIPVisionLoader", clip_name="dino_v3_L_naf_fp32.safetensors")
    if kind != "pixal3d":
        return g("Trellis2Conditioning", clip_vision_model=eye, image=cut)
    if fov:
        return g("Pixal3DConditioning", clip_vision_model=eye, image=cut, camera_angle_x=fov)
    seen = g(
        "MoGeInference", moge_model=g("LoadMoGeModel", model_name="moge_2_vitl_normal_fp16.safetensors"), image=cut,
        resolution_level=9, fov_x_degrees=0.0, batch_size=1, force_projection=True, apply_mask=True, refine_steps=0,
    )  # fmt: skip
    fov = g("MoGeGeometryToFOV", moge_geometry=seen, axis="horizontal", unit="degrees")
    return g("Pixal3DConditioning", clip_vision_model=eye, image=cut, camera_angle_x=fov)


def shaped(picture, kind, seed, resolution, triangles, texture, name, cells=768, fov=None):
    g = Graph()
    turbo = kind == "turbo"
    file = {"pixal3d": "pixal3d_int8_convrot", "trellis": "trellis_2_int8_convrot", "turbo": "trellis_2_turbo_int8_convrot"}[kind]
    model = g("UNETLoader", unet_name=file + ".safetensors", weight_dtype="default")
    form, paint = (g("VAELoader", vae_name=f"trellis_2_{n}_vae_bf16.safetensors") for n in ("shape", "texture"))
    seen = conditioned(g, picture, kind, fov)
    guided = g("RescaleCFG", model=g("CFGOverride", model=model, cfg=1.0, start_percent=0.667, end_percent=1.0), multiplier=0.7)
    guided = g("ModelSamplingSD3", model=guided, shift=5.0)
    fine = model if turbo else g("RescaleCFG", model=g("CFGOverride", model=model, cfg=1.0, start_percent=0.769, end_percent=1.0), multiplier=0.5)

    def sample(model, stage, latent, steps, cfg, scheduler="normal", more=0):
        return g(
            "KSampler", model=model, seed=seed + more, steps=steps, cfg=cfg, sampler_name="euler", scheduler=scheduler,
            positive=stage[0], negative=stage[1], latent_image=latent, denoise=1.0,
        )  # fmt: skip

    rough = sample(guided, seen, g("EmptyTrellis2LatentStructure", batch_size=1), 12, 7.5)
    voxels = g("VaeDecodeStructureTrellis2", samples=rough, vae=form, resolution="32")
    first = g("Trellis2ShapeStage", positive=seen[0], negative=seen[1], voxel=voxels)
    small = sample(fine, first, first[2], *((4, 1.0) if turbo else (12, 7.5)))
    second = g("Trellis2UpsampleStage", positive=first[0], negative=first[1], shape_latent=small, vae=form, target_resolution=resolution)
    large = sample(fine, second, second[2], *((4, 1.0) if turbo else (12, 7.5)), "simple")
    raw = g("VaeDecodeShapeTrellis", samples=large, vae=form)
    third = g("Trellis2TextureStage", positive=second[0], negative=second[1], shape_latent=large)
    colours = sample(model, third, third[2], 12, 1.0, more=1)
    colours = g("VaeDecodeTextureTrellis", samples=colours, vae=paint, shape_subdivides=raw[1])
    closed = g("RemeshMesh", {"sign_mode": "solid", "sign_mode.fill": 20.0, "sign_mode.qef": False}, mesh=raw, resolution=cells, band=1.0, project_back=0.0, fix_poles=False, smooth_iters=8, drop_small_components=0.01, precluster_max_verts=20_000_000)
    dense = g("DecimateMesh", {"placement_mode": "midpoint"}, mesh=closed, target_face_count=1_000_000)
    g("SaveGLB", mesh=dense, filename_prefix=f"meshes/{name}-dense")
    light = g("MeshSmoothNormals", mesh=g("DecimateMesh", {"placement_mode": "midpoint"}, mesh=closed, target_face_count=triangles), crease_angle=180.0)
    light = g("UnwrapMesh", mesh=light, segmenter="pec", resolution=texture, padding=2, weld_distance=0.0002)
    baked = g("BakeTextureFromVoxel", mesh=light, voxel_colors=colours, texture_size=texture, reference_mesh=raw)
    normal = g("BakeNormalMapFromMesh", low_poly=light, high_poly=closed, resolution=texture, cage_distance=0.02, ignore_backfaces=True)
    done = g("ApplyTextureToMesh", mesh=light, base_color=baked[0], metallic=baked[1], roughness=baked[2], normal_map=normal)
    g("SaveGLB", mesh=done, filename_prefix=f"meshes/{name}")
    return g


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("pictures", nargs="+", type=Path)
    parser.add_argument("--with", dest="kind", default="pixal3d", choices=("pixal3d", "trellis", "turbo"))
    parser.add_argument("--seeds", default="1")
    parser.add_argument("--resolution", type=int, default=1024, help="cells along the longest side, 1024 to 2048")
    parser.add_argument("--cells", type=int, default=768, help="cells along the longest side of the closed surface")
    parser.add_argument("--triangles", type=int, default=60_000)
    parser.add_argument("--texture", type=int, default=2048)
    parser.add_argument("--minutes", type=float, default=13.0)
    parser.add_argument("--fov", type=float, help="degrees that the picture is wide; without it MoGe-2 finds them out, whose weights are for non-commercial use since 2026-12-11")
    parser.add_argument("--card-gb", type=float, default=None, help="how much of the card it may take (without: all)")
    a = parser.parse_args()
    began = time.time()
    with Comfy(card_gb=a.card_gb) as comfy:
        print(f"started after {time.time() - began:.0f} s", flush=True)
        for seed in map(int, a.seeds.split(",")):
            for picture in a.pictures:
                name = f"{picture.stem}-{a.kind}-{seed}"
                if any((ROOT / "out/meshes").glob(f"{name}_*.glb")):
                    continue
                if time.time() - began > a.minutes * 60:
                    raise SystemExit(f"out of time before {name}")
                shutil.copy(picture, ROOT / "in" / picture.name)
                start = time.time()
                try:
                    comfy.run(shaped(picture.name, a.kind, seed, a.resolution, a.triangles, a.texture, name, a.cells, a.fov))
                    print(f"{name}: {time.time() - start:.1f} s", flush=True)
                except RuntimeError as error:
                    print(f"{name}: {error}", flush=True)
                    if comfy.server.poll() is not None:
                        raise SystemExit(75) from None


if __name__ == "__main__":
    main()
