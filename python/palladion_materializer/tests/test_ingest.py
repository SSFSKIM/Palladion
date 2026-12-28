"""What ingest records of a video file (C6-D7 `media`): its colour, with what S4 measured in place of missing tags, and what
keeps the engine from decoding it as it stands."""

import subprocess
from fractions import Fraction
from pathlib import Path

import pytest

from palladion_materializer.ingest import UNTAGGED_COLOUR, probe_video


def make(path: Path, *args: str, source: str = "testsrc2=s=64x48:r=30:d=1") -> dict:
    subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", source, *args, str(path)], check=True)
    return probe_video(path)


def test_an_untagged_file_has_the_measured_colour(tmp_path):
    media = make(tmp_path / "a.mp4", "-c:v", "mpeg4")
    assert media["colour"] == {**UNTAGGED_COLOUR, "tagged": False}
    assert (media["frames"], media["frame_rate"], media["audio"]) == (30, [30, 1], None)
    assert "irregular" not in media


def test_a_tagged_file_keeps_its_tags(tmp_path):
    media = make(tmp_path / "a.mkv", "-vf", "setparams=colorspace=bt709:color_primaries=bt709:color_trc=bt709:range=tv", "-c:v",
                 "ffv1")
    assert media["colour"] == {"matrix": "bt709", "range": "limited", "transfer": "bt709", "primaries": "bt709",
                               "chroma_location": "left", "tagged": True}


@pytest.mark.parametrize("size,matrix", [("1280x720", "bt709"), ("720x576", "bt601")])
def test_an_editing_programs_file_in_hd_is_bt709_where_it_does_not_say(tmp_path, size, matrix):
    media = make(tmp_path / "a.mov", "-c:v", "prores_ks", source=f"testsrc2=s={size}:r=30:d=0.1")
    assert media["colour"]["matrix"] == matrix
    media = make(tmp_path / "b.mov", "-vf", "setparams=colorspace=smpte170m", "-c:v", "prores_ks", source=f"testsrc2=s={size}:r=30:d=0.1")
    assert media["colour"]["matrix"] == "bt601"  # as it says


def test_a_tag_is_kept_without_the_others(tmp_path):
    media = make(tmp_path / "a.mkv", "-vf", "setparams=color_trc=smpte2084", "-c:v", "ffv1")
    assert (media["colour"]["transfer"], media["colour"]["matrix"]) == ("smpte2084", "bt601")


@pytest.mark.parametrize("filters,why", [
    ("select='not(between(n,5,12))'", "a variable frame rate"),
    ("setsar=4/3", "pixels that are not square (4:3)"),
])
def test_what_the_engine_cannot_decode_is_recorded(tmp_path, filters, why):
    media = make(tmp_path / "a.mkv", "-vf", filters, "-fps_mode", "passthrough", "-c:v", "ffv1")
    assert media["irregular"] == [why]


def test_a_turned_file_is_recorded(tmp_path):
    make(tmp_path / "a.mp4", "-c:v", "mpeg4")
    subprocess.run(["ffmpeg", "-v", "error", "-display_rotation", "90", "-i", str(tmp_path / "a.mp4"), "-c", "copy",
                    str(tmp_path / "b.mp4")], check=True)
    assert probe_video(tmp_path / "b.mp4")["irregular"] == ["a rotation of 90 degrees"]


def test_a_file_in_red_green_and_blue_says_so(tmp_path):
    colour = make(tmp_path / "a.mkv", "-pix_fmt", "bgra", "-c:v", "ffv1")["colour"]
    assert (colour["matrix"], colour["range"], colour["transfer"]) == ("rgb", "full", "srgb")
    assert make(tmp_path / "c.mkv", "-pix_fmt", "gray", "-c:v", "ffv1")["colour"]["matrix"] == "rgb"


@pytest.mark.parametrize("stated,aspect", [("10/11", Fraction(10, 11)), ("4/3", Fraction(4, 3)), ("1", 1), ("0", 1)])
def test_a_pixel_has_the_aspect_the_file_states(tmp_path, stated, aspect):
    make(tmp_path / "a.mkv", "-vf", f"setsar={stated}", "-c:v", "ffv1")
    assert probe_video(tmp_path / "a.mkv", decode=False)["shown"]["square"] == aspect
