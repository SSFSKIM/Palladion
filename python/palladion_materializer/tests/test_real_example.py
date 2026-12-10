"""Opt-in (``-m real``): C6's example scene with real speech (C6 M4, "Real speech").

``palladion-materializer run examples/circle_area/scene.py`` against ElevenLabs and R2, with
the audio going to the host's real blob store (the one the examples job reads). The first run
spends one utterance and writes ``examples/circle_area/scene.lock/``, which is committed; once
it is, the run makes no call. A clip is then rendered from the closed package and muxed with
the locked speech blob by ``ffmpeg`` (the production mux is C7's), and the narration is
audible at the frame where the cue's shape starts to fade in. Needs the release build.
"""

from __future__ import annotations

import json
import shutil
import subprocess
import sys
from decimal import Decimal
from pathlib import Path

import numpy as np
import pytest

from conftest import _REAL_HOME
from helpers import Env
from test_real_openrouter import evidence, keep_ledger, secret
from test_run_engine import CLI, EXAMPLE

from palladion_materializer.engine import script_python
from palladion_materializer.formats import read_lock
from palladion_materializer.formats.speech import FLICKS_PER_SECOND

pytestmark = [pytest.mark.real, pytest.mark.engine, pytest.mark.own_project]

STORE = _REAL_HOME / "blobs"  # the host's real store: the example's audio is placed there on purpose


@pytest.fixture
def host(tmp_path, engine_runtime_dir):
    files = {k: str(secret(n)) for k, n in (("PALLADION_S3_ENDPOINT_FILE", "R2_ENDPOINT"),
                                             ("PALLADION_S3_ACCESS_KEY_ID_FILE", "R2_ACCESS_KEY_ID"),
                                             ("PALLADION_S3_SECRET_ACCESS_KEY_FILE", "R2_SECRET_ACCESS_KEY"))}
    env = Env(tmp_path / "host", remote="s3://palladion-blobs", extra_env={
        **files, "PALLADION_S3_REGION": "auto", "PALLADION_ELEVENLABS_KEY_FILE": str(secret("ELEVENLABS_API_KEY")),
        "PALLADION_CLI": str(CLI), "PALLADION_PYTHON": script_python(), "PALLADION_BLOB_ROOT": str(STORE),
        "PALLADION_RUNTIME_DIR": engine_runtime_dir})
    env.home.mkdir(parents=True)
    (env.home / "config.json").write_text(json.dumps({"accounts": {"elevenlabs": "studio"}}))
    yield env
    keep_ledger(env, tmp_path)


def _rms(pcm: np.ndarray, t0: float, t1: float, rate: int) -> float:
    seg = pcm[int(t0 * rate):int(t1 * rate)].astype(np.float64)
    return float(np.sqrt(np.mean(seg * seg))) if len(seg) else 0.0


def test_the_example_is_materialized_with_real_speech_and_its_clip_carries_it(host, tmp_path):
    out = tmp_path / "out"
    p = subprocess.run([sys.executable, "-m", "palladion_materializer.cli", "--json", "run", str(EXAMPLE),
                        "--out", str(out)], env=host.env(), capture_output=True, text=True, timeout=900)
    log = json.loads(p.stdout or "{}")
    evidence(test="example-run", status=p.returncode, steps=[s["step"] for s in log.get("steps", [])],
             rows=[{k: r[k] for k in ("asset", "state", "cost_amount", "cost_unit", "client_request_id")}
                   for r in host.rows()])
    assert p.returncode == 0, p.stdout + p.stderr
    entry = read_lock(EXAMPLE.with_name("scene.lock")).assets["narr/area"]
    assert entry["speech"]["timestamps"]["trust"] == "cue"

    # The clip: every frame of the package at 640x360, raw, then encoded with the locked audio.
    frames = tmp_path / "frames"
    subprocess.run([str(CLI), "render", log["package"], "--size", "640x360", "--out", str(frames)],
                   env=host.env(), check=True, capture_output=True, timeout=900)
    meta = json.loads((frames / "frames.json").read_text())
    raw = tmp_path / "all.rgba"
    with open(raw, "wb") as f:
        for fr in meta["frames"]:
            f.write((frames / fr["file"]).read_bytes())
    hx = entry["blob"].split(":", 1)[1]
    wav = STORE / "sha256" / hx[:2] / hx
    clip = tmp_path / "clip.mp4"
    ffmpeg = shutil.which("ffmpeg")
    subprocess.run([ffmpeg, "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgba", "-s", "640x360", "-r", "30",
                    "-i", str(raw), "-i", str(wav), "-c:v", "mpeg4", "-q:v", "4", "-c:a", "aac", "-shortest",
                    str(clip)], check=True, timeout=900)

    # The audio in the clip, decoded back, and the cue's word ("circle") in it.
    rate = 24000
    pcm = np.frombuffer(subprocess.run([ffmpeg, "-v", "error", "-i", str(clip), "-f", "s16le", "-ac", "1", "-ar",
                                        str(rate), "-"], check=True, capture_output=True).stdout, dtype="<i2")
    word = next(w for w in entry["speech"]["words"] if w["w"].strip(".,").lower() == "circle")
    t0 = word["t0"] / FLICKS_PER_SECOND
    cue_frame = round(Decimal(word["t0"]) * 30 / FLICKS_PER_SECOND)
    t1 = word["t1"] / FLICKS_PER_SECOND
    speaking, before = _rms(pcm, t0, t1, rate), _rms(pcm, 0, 0.05, rate)
    # The circle starts to fade in at the cue's frame: the frame before it has none of its colour.
    def blue(i):
        px = np.frombuffer((frames / meta["frames"][i]["file"]).read_bytes(), np.uint8).reshape(360, 640, 4)
        return int(px[150:210, 140:220, 2].astype(int).mean())
    evidence(test="example-clip", cue_frame=cue_frame, word_rms=speaking, lead_rms=before,
             blue_before=blue(cue_frame - 1), blue_after=blue(cue_frame + 15), frames=len(meta["frames"]))
    assert speaking > 500 and speaking > 5 * before
    assert blue(cue_frame + 15) > blue(cue_frame - 1) + 20
