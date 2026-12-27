"""What each model is told to make a job: its graph for ComfyUI, or its program's command line."""

from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
import time
from pathlib import Path

from comfy import Comfy, Graph, dies_with_us
from weights import FILES, MODELS, PROGRAMS, made_with

# A mesh comes rich: what a film needs less of is taken off at home, as often as one likes, from what was paid for once.
TRIANGLES = 300_000
PICTURE = 4096


class Models:
    def __init__(self, root: Path, card_gb: float):
        self.root, self.card_gb = root, card_gb
        self.comfy: Comfy | None = None
        self.child: subprocess.Popen | None = None

    def pids(self) -> list[int]:
        return [p.pid for p in (self.comfy and self.comfy.server, self.child) if p]

    def close(self) -> None:
        if self.child is not None:
            self.child.kill()
            self.child.wait()
        if self.comfy is not None:
            self.comfy.close()
        self.comfy = self.child = None

    def made_with(self, model: str) -> dict[str, str]:
        """What lies here for a model, by hash, once it is seen to be what this code wants."""
        m = MODELS[model]
        there = {self.root / PROGRAMS[m.program].folder / ".palladion": PROGRAMS[m.program].commit,
                 **{(at := self.root / FILES[f].place).with_name(at.name + ".checked"): FILES[f].sha256 for f in m.files},
                 self.root / "venv/.palladion": hashlib.sha256(Path(__file__).with_name("requirements.txt").read_bytes()).hexdigest()}
        for mark, wanted in there.items():
            if not mark.exists() or mark.read_text().strip() != wanted:
                raise RuntimeError(f"the machine with the card lacks what {model} needs ({mark.relative_to(self.root)} is not there, or is of another version): "
                                   f"palladion-materializer card setup {model}")
        return made_with(model)

    def run(self, job: dict, folder: Path, until: float) -> list[str]:
        """Makes the job; the names of what lies in ``folder/out`` then, the main one first."""
        return {"flux-2-klein-4b": self.draw, "marigold-v2-albedo": self.unlit, "pixal3d": self.solid, "skintokens": self.rig}[job["model"]](job, folder, until)

    def _comfy(self, graph: Graph, node, folder: Path, name: str, until: float) -> list[str]:
        if self.comfy is None:
            self.comfy = Comfy(self.root, self.card_gb)
            self.comfy.ready()
        files = self.comfy.run(graph, until)
        (made,) = files[tuple.__getitem__(node, 0)]
        shutil.move(made, folder / "out" / name)
        return [name]

    def _input(self, folder: Path, i: int, end: str) -> str:
        """The job's input where ComfyUI looks for one; its name there."""
        (self.root / "in").mkdir(exist_ok=True)
        for old in (self.root / "in").iterdir():  # ComfyUI has a folder of its own there
            if old.is_file() and time.time() - old.stat().st_mtime > 86400:
                old.unlink(missing_ok=True)
        shutil.copyfile(folder / "in" / str(i), self.root / "in" / f"{folder.name}-{i}{end}")
        return f"{folder.name}-{i}{end}"

    def draw(self, job: dict, folder: Path, until: float) -> list[str]:
        wide, high = job["size"]
        g = Graph()
        model = g("UNETLoader", unet_name="flux-2-klein-4b-fp8.safetensors", weight_dtype="default")
        clip = g("CLIPLoader", clip_name="qwen_3_4b_fp8_mixed.safetensors", type="flux2", device="default")
        vae = g("VAELoader", vae_name="flux2-vae.safetensors")
        positive = g("CLIPTextEncode", text=job["spec"]["prompt"], clip=clip)
        negative = g("ConditioningZeroOut", conditioning=positive)
        for i, _ in enumerate(job["inputs"]):
            picture = g("LoadImage", image=self._input(folder, i, ".png"))
            latent = g("VAEEncode", pixels=picture, vae=vae)
            positive = g("ReferenceLatent", conditioning=positive, latent=latent)
            negative = g("ReferenceLatent", conditioning=negative, latent=latent)
        latent = g("SamplerCustomAdvanced", noise=g("RandomNoise", noise_seed=job["seed"]),
                   guider=g("CFGGuider", model=model, positive=positive, negative=negative, cfg=1.0),
                   sampler=g("KSamplerSelect", sampler_name="euler"), sigmas=g("Flux2Scheduler", steps=4, width=wide, height=high),
                   latent_image=g("EmptyFlux2LatentImage", width=wide, height=high, batch_size=1))
        out = g("SaveImage", images=g("VAEDecode", samples=latent, vae=vae), filename_prefix=folder.name)
        return self._comfy(g, out, folder, "picture.png", until)

    def unlit(self, job: dict, folder: Path, until: float) -> list[str]:
        """The same picture without light, the own colour of what it shows: one step from the picture itself, without noise. As large as it learnt from,
        whatever came; what is clear lies on light grey."""
        g = Graph()
        vae = g("VAELoader", vae_name="marigold_v2_albedo_vae.safetensors")
        model = g("LoraLoaderModelOnly", model=g("UNETLoader", unet_name="qwen_image_edit_2509_int8_convrot.safetensors", weight_dtype="default"),
                  lora_name="marigold_v2_albedo.safetensors", strength_model=1.0)
        model = g("ModelSamplingAuraFlow", model=model, shift=1.73, sampling="img_to_img_velocity")
        image = g("LoadImage", image=self._input(folder, 0, ".png"))
        ground = g("GetImageSize", image=image)
        ground = g("EmptyImage", width=ground[0], height=ground[1], batch_size=1, color=0xCCCCCC)
        image = g("ImageCompositeMasked", destination=ground, source=image, x=0, y=0, resize_source=False, mask=g("InvertMask", mask=image[1]))
        image = g("ImageScaleToTotalPixels", image=image, upscale_method="lanczos", megapixels=1.32, resolution_steps=16)
        latent = g("SamplerCustomAdvanced", noise=g("DisableNoise"), sampler=g("KSamplerSelect", sampler_name="euler"), sigmas=g("ManualSigmas", sigmas="0.5, 0"),
                   guider=g("BasicGuider", model=model, conditioning=g("ConditioningLoader", conditioning_name="marigold_v2_albedo_conditioning.safetensors")),
                   latent_image=g("VAEEncode", pixels=image, vae=vae))
        out = g("MarigoldV2PostProcess", image=g("VAEDecode", samples=latent, vae=vae), prediction="albedo")
        return self._comfy(g, g("SaveImage", images=out, filename_prefix=folder.name), folder, "picture.png", until)

    def solid(self, job: dict, folder: Path, until: float) -> list[str]:
        """glTF's own space: y up, facing +z, the longest side 1."""
        seed = job["seed"]
        g = Graph()
        model = g("UNETLoader", unet_name="pixal3d_int8_convrot.safetensors", weight_dtype="default")
        form, paint = (g("VAELoader", vae_name=f"trellis_2_{n}_vae_bf16.safetensors") for n in ("shape", "texture"))
        image = g("LoadImage", image=self._input(folder, 0, ".png"))
        mask = g("RemoveBackground", image=image, resolution=1024,
                 bg_removal_model=g("LoadBackgroundRemovalModel", bg_removal_name="birefnet.safetensors"))
        cut = g("ImageCropToMask", images=image, masks=mask, width=1024, height=1024, pad_factor=1.1, grow_mask=0, background="#000000")
        seen = g("Pixal3DConditioning", clip_vision_model=g("CLIPVisionLoader", clip_name="dino_v3_L_naf_fp32.safetensors"),
                 image=cut, camera_angle_x=float(job["spec"].get("fov", 40)))

        def guided(start, strength):
            return g("RescaleCFG", model=g("CFGOverride", model=model, cfg=1.0, start_percent=start, end_percent=1.0), multiplier=strength)

        def sample(model, stage, latent, cfg, scheduler="normal", more=0):
            return g("KSampler", model=model, seed=(seed + more) % 2**63, steps=12, cfg=cfg, sampler_name="euler", scheduler=scheduler,
                     positive=stage[0], negative=stage[1], latent_image=latent, denoise=1.0)

        rough = sample(g("ModelSamplingSD3", model=guided(0.667, 0.7), shift=5.0), seen, g("EmptyTrellis2LatentStructure", batch_size=1), 7.5)
        first = g("Trellis2ShapeStage", positive=seen[0], negative=seen[1],
                  voxel=g("VaeDecodeStructureTrellis2", samples=rough, vae=form, resolution="32"))
        fine = guided(0.769, 0.5)
        second = g("Trellis2UpsampleStage", positive=first[0], negative=first[1], shape_latent=sample(fine, first, first[2], 7.5),
                   vae=form, target_resolution=1024)
        large = sample(fine, second, second[2], 7.5, "simple")
        raw = g("VaeDecodeShapeTrellis", samples=large, vae=form)
        third = g("Trellis2TextureStage", positive=second[0], negative=second[1], shape_latent=large)
        colours = g("VaeDecodeTextureTrellis", samples=sample(model, third, third[2], 1.0, more=1), vae=paint, shape_subdivides=raw[1])
        closed = g("RemeshMesh", {"sign_mode": "solid", "sign_mode.fill": 20.0, "sign_mode.qef": False}, mesh=raw, resolution=768,
                   band=1.0, project_back=0.0, fix_poles=False, smooth_iters=8, drop_small_components=0.01, precluster_max_verts=20_000_000)
        light = g("DecimateMesh", {"placement_mode": "midpoint"}, mesh=closed, target_face_count=TRIANGLES)
        light = g("UnwrapMesh", mesh=g("MeshSmoothNormals", mesh=light, crease_angle=180.0), segmenter="pec", resolution=PICTURE,
                  padding=2, weld_distance=0.0002)
        baked = g("BakeTextureFromVoxel", mesh=light, voxel_colors=colours, texture_size=PICTURE, reference_mesh=raw)
        relief = g("BakeNormalMapFromMesh", low_poly=light, high_poly=closed, resolution=PICTURE, cage_distance=0.02, ignore_backfaces=True)
        done = g("ApplyTextureToMesh", mesh=light, base_color=baked[0], metallic=baked[1], roughness=baked[2], normal_map=relief)
        return self._comfy(g, g("SaveGLB", mesh=done, filename_prefix=folder.name), folder, "mesh.glb", until)

    def rig(self, job: dict, folder: Path, until: float) -> list[str]:
        if self.comfy is not None:  # the rigger is to have the lane's share of the card to itself
            self.comfy.close()
            self.comfy = None
        spec = job["spec"]
        told = {"body": spec.get("body", "person"), "fingers": spec.get("fingers", False), "hangs": spec.get("hangs", False),
                "seed": job["seed"] % 2**32, "card_gb": self.card_gb}
        self.child = subprocess.Popen(
            [str(self.root / "venv/bin/python"), "-B", str(Path(__file__).with_name("rig.py")), str(self.root / "skintokens"),
             str(folder / "in/0"), str(folder / "out/rigged.glb"), json.dumps(told)],
            stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env={**os.environ, "HF_HUB_OFFLINE": "1"},
            preexec_fn=dies_with_us)
        try:
            said, _ = self.child.communicate(timeout=max(1.0, until - time.monotonic()))
            text = said.decode(errors="replace").strip()
            print(text, flush=True)
            if self.child.returncode:
                raise RuntimeError(text.splitlines()[-1] if text else f"the rigger ended with {self.child.returncode}")
        except subprocess.TimeoutExpired:
            raise RuntimeError("it took too long and was stopped") from None
        finally:
            if self.child.poll() is None:
                self.child.kill()
                self.child.wait()
            self.child = None
        return ["rigged.glb"]
