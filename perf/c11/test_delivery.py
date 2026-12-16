"""The clock ends at file close. Verify the completed file separately."""
import hashlib
import json
import subprocess

import pytest

from perf.c11 import delivery


def test_actual_device_not_requested_settings():
    line = "palladiond: device: backend=metal adapter=Apple M2 Pro driver=macOS Version 27 (Build 42) validation=on\n"
    for state in ("api", "shader", "api+shader", "off"):
        result = delivery.device("MTL_DEBUG_LAYER=0\n" + line.replace("=on", "=" + state))
        assert result["validation"] is (state != "off")
    assert delivery.device(line.replace("metal", "vulkan"))["validation"] is True
    assert delivery.device(line)["driver"] == "macOS Version 27 (Build 42)"
    for log in ("", line+line, "MTL_DEBUG_LAYER=0", line.replace("=on", "=unknown"),
                line.replace("=on", "=off") + line.replace("=on", "=unknown")):
        with pytest.raises(ValueError):
            delivery.device(log)


def test_short_duplicate_and_wrong_clock(tmp_path, monkeypatch):
    # CPU-only lossless file; descriptor and job report mirror the existing --encode reply.
    target = tmp_path / "scene.mkv"
    subprocess.run(["ffmpeg", "-v", "error", "-f", "rawvideo", "-pixel_format", "rgb24",
                    "-video_size", "32x18", "-framerate", "60", "-i", "pipe:0",
                    "-c:v", "ffv1", "-threads", "1", str(target)], check=True,
                   input=b"".join(bytes([i])*32*18*3 for i in range(6)))
    build = dict(job="build", ok=True, rate=[60, 1], frames=6, package_hash="a"*64)
    encode = dict(job="encode", ok=True, backend_errors=0, rate=[60, 1], size=[32, 18], frames=6,
                  rendered=6, reused=0, cached=0, device="metal Apple M2 Pro", sink="readback",
                  diagnostics=[], readbacks=0, cache_readback_bytes=0)
    report = dict(status=0, jobs=[build, encode], preset="preview", cache=False)
    entries = [dict(frame=i, source="rendered", render_key=f"{i:064x}") for i in range(6)]
    sidecar = dict(format="palladion.encode/0", sink="readback", frames=entries,
                   width=32, height=18, rate="60/1", preset_key="b"*64, render_epoch="c"*64)

    decodes = {}
    def check():
        (tmp_path / "report.json").write_text(json.dumps(report))
        (tmp_path / "scene.mkv.json").write_text(json.dumps(sidecar))
        return delivery.verify(tmp_path, decodes=decodes)
    verified = check()
    assert verified["committed"] == 6
    assert verified["review_clip_sha256"] == hashlib.sha256(target.read_bytes()).hexdigest()
    assert verified["timeline"] == [[x["render_key"], "rendered"] for x in entries]
    # A deferred pair may share a decode, never the manifest or an immediate probe.
    with monkeypatch.context() as patch:
        patch.setattr(delivery, "_decoded", lambda *args: pytest.fail("decoded identical file twice"))
        assert check() == verified
    assert delivery.verify(tmp_path) == verified
    original = target.read_bytes()
    target.write_bytes(b"truncated")
    with pytest.raises(ValueError, match="decode"):
        check()
    target.write_bytes(original)
    sidecar["width"] = encode["size"][0] = 30
    with pytest.raises(ValueError, match="extent"):
        check()
    sidecar["width"] = encode["size"][0] = 32
    report["cache"] = True
    encode.update(readbacks=6, cache_readback_bytes=6*32*18*4)
    encode["diagnostics"] = [{"code": "FRAME_CACHE_WRITE_FAILED", "severity": "warning"}]
    with pytest.raises(ValueError, match="cache write"):
        check()
    encode["diagnostics"] = []
    assert check()["readbacks"] == 6
    encode["cache_readback_bytes"] -= 1
    with pytest.raises(ValueError, match="readback"):
        check()
    encode.update(readbacks=0, cache_readback_bytes=0)
    entries[3]["frame"] = 2
    with pytest.raises(ValueError, match="order"):
        check()
    entries[3]["frame"] = 3
    sidecar["rate"] = "30/1"
    build["rate"] = encode["rate"] = [30, 1]
    with pytest.raises(ValueError, match="clock"):
        check()
    sidecar["rate"] = "60/1"
    build["rate"] = encode["rate"] = [60, 1]
    entries.append(dict(frame=6, source="rendered", render_key="f"*64))
    build["frames"] = encode["frames"] = encode["rendered"] = 7
    with pytest.raises(ValueError, match="decoded"):
        check()
