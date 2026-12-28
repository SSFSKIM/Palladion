"""Source statements survive rewriting a texture, and a service that throws the original texture away."""

import io
import struct
import xml.etree.ElementTree as ET

import numpy as np
import pytest
from helpers import Env, manifest, outcomes
from PIL import Image, PngImagePlugin
from test_assets_3d import approve, solid, thing
from test_recipes import _quad, made

from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.formats import read_lock
from palladion_materializer.recipes.glb import Glb

# From a Meshy JPEG. Only the content id is replaced.
MESHY = '''<?xpacket begin="\ufeff" id="W5M0MpCehiHzreSzNTczkc9d"?>
<x:xmpmeta xmlns:x="adobe:ns:meta/">
 <rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
  <rdf:Description rdf:about=""
    xmlns:xmp="http://ns.adobe.com/xap/1.0/"
    xmlns:dc="http://purl.org/dc/elements/1.1/"
    xmlns:Iptc4xmpExt="http://iptc.org/std/Iptc4xmpExt/2008-02-29/"
    xmlns:meshy="https://www.meshy.ai/ns/aigc/1.0/"
    xmp:CreateDate="2026-12-28T06:13:38Z"
    dc:publisher="Meshy"
    Iptc4xmpExt:DigitalSourceType="http://cv.iptc.org/newscodes/digitalsourcetype/trainedAlgorithmicMedia"
    meshy:AIGenerated="true"
    meshy:Provider="Meshy"
    meshy:System="blueberry-20261031"
    meshy:ContentID="example-one"
    meshy:Info="https://www.meshy.ai/ai-content-detection"/>
 </rdf:RDF>
</x:xmpmeta>
<?xpacket end="w"?>'''


def picture(fmt, packet=None):
    buf = io.BytesIO()
    info = PngImagePlugin.PngInfo()
    if packet:
        info.add_itxt("XML:com.adobe.xmp", packet)
    Image.new("RGB", (96, 96), (0, 133, 45)).save(buf, fmt, **({"pnginfo": info} if fmt == "PNG" else {"xmp": packet.encode() if packet else b""}))
    return buf.getvalue()


def mesh(tmp_path, packet):
    g = _quad(tmp_path, np.full((96, 96, 2), .5))
    g.doc["materials"][0]["pbrMetallicRoughness"] = {"baseColorTexture": {"index": 0}}
    g.doc["asset"]["extras"] = {"other": "kept"}
    g.doc["images"][0].update(bufferView=g.hold(picture("JPEG", packet)), mimeType="image/jpeg")
    p = tmp_path / "in.glb"
    p.write_bytes(g.bytes())
    return p


def test_a_jpeg_written_anew_as_png_keeps_the_whole_packet(tmp_path):
    limits = {"limits": {"picture": 32, "triangles": 100}}
    _, plain = made(tmp_path / "plain", mesh(tmp_path, None), limits)
    done, signed = made(tmp_path / "signed", mesh(tmp_path, MESHY), limits)
    assert plain.doc["asset"]["extras"] == {"other": "kept"}
    assert plain.doc["images"] and plain.doc["images"][0]["mimeType"] == "image/png"
    assert signed.doc["asset"]["extras"] == {"other": "kept", "signs": [{"xmp": MESHY}]}
    assert done["media"]["signs"] == [{"xmp": MESHY}]
    with Image.open(io.BytesIO(signed.picture(0))) as im, Image.open(io.BytesIO(plain.picture(0))) as original:
        assert im.info["xmp"] == MESHY.encode()
        assert im.tobytes() == original.tobytes()
    assert signed.picture(0).count(b"XML:com.adobe.xmp") == 1


def test_a_rigger_does_not_break_the_chain_or_change_a_purchase(tmp_path):
    env = Env(tmp_path)
    store = BlobStore(env.home / "blobs")
    base = store.put_file(mesh(tmp_path, MESHY))
    rig = solid("rig", "skeleton", [{"role": "mesh", "source": {"kind": "blob", "blob": base}}])
    m, lock = env.checkout("a", manifest(rig, thing("figure", "rig")))
    env.materialize(m, lock)
    approve(env, lock, "rig")
    raw = read_lock(lock).assets["rig"]
    assert b"example-one" not in store.get(raw["blob"]).read_bytes()  # the service's unmarked answer stays unmarked
    assert raw["media"]["signs"] == [{"xmp": MESHY}]
    got = outcomes(env.materialize(m, lock))["figure"]
    assert Glb.read(store.get(got["blob"])).doc["asset"]["extras"]["signs"] == raw["media"]["signs"]
    approve(env, lock, "figure")
    assert outcomes(env.materialize(m, lock))["figure"]["outcome"] == "locked" and len(env.calls()) == 1


@pytest.mark.parametrize("fmt", ["JPEG", "PNG"])
def test_several_sources_one_xmp_without_reencoding_or_accumulating(fmt):
    from palladion_materializer import signs

    other = MESHY.replace("example-one", "example-two")
    base = picture(fmt, MESHY)
    both = [{"xmp": MESHY}, {"xmp": other}]
    out = signs.signed(base, both)
    assert signs.picture(out) == both
    assert signs.signed(out, both) == out
    with Image.open(io.BytesIO(out)) as im:
        assert im.tobytes() == Image.open(io.BytesIO(base)).tobytes()
        text = im.info["xmp"]
        ET.fromstring(text)
        assert b"trainedAlgorithmicMedia" in text and b"example-one" in text and b"example-two" in text
    assert out.count(b"XML:com.adobe.xmp" if fmt == "PNG" else b"\xff\xe1") == 1


def test_damaged_or_unrelated_statements_are_not_passed_on(caplog):
    from palladion_materializer import signs

    for packet in (MESHY[:-20], '<!DOCTYPE x [<!ENTITY no "bad">]>' + MESHY, MESHY + " " * 70000):
        assert not signs.picture(picture("PNG", packet))
    bad = bytearray(picture("JPEG", MESHY))
    struct.pack_into(">H", bad, bad.index(b"\xff\xe1") + 2, 65535)
    assert not signs.picture(bytes(bad))
    assert caplog.records
    assert not signs.picture(picture("PNG", '<x:xmpmeta xmlns:x="adobe:ns:meta/">trainedAlgorithmicMedia</x:xmpmeta>'))
    info = PngImagePlugin.PngInfo()
    info.add_text("prompt", "notes on a scene")
    out = io.BytesIO()
    Image.new("RGB", (1, 1)).save(out, "PNG", pnginfo=info)
    assert not signs.picture(out.getvalue())


def test_explicit_png_statement_but_not_a_prompt_goes_into_the_result():
    from palladion_materializer import signs

    info = PngImagePlugin.PngInfo()
    info.add_text("prompt", "private")
    info.add_itxt("AIGC", '{"Label":"1","ContentProducer":"Example"}')
    out = io.BytesIO()
    Image.new("RGB", (1, 1)).save(out, "PNG", pnginfo=info)
    records = signs.picture(out.getvalue())
    assert records == [{"AIGC": '{"Label":"1","ContentProducer":"Example"}'}]
    assert signs.picture(signs.signed(picture("JPEG"), records)) == records


def test_a_standalone_picture_rewritten_by_a_recipe_keeps_its_sign(tmp_path):
    import json

    from palladion_materializer import recipes, signs

    raw = picture("WEBP", MESHY)
    (tmp_path / "in.webp").write_bytes(raw)
    (tmp_path / "job.json").write_text(json.dumps({"recipe": {"name": "shorn", "parameters": {}}, "form": None, "inputs": [["picture", "in.webp"]]}))
    done = recipes.run(tmp_path)
    assert done["ok"] and done["main"] == "shorn.png"
    with Image.open(tmp_path / "out" / "shorn.png") as im, Image.open(io.BytesIO(raw)) as orig:
        assert im.tobytes() == orig.tobytes()
        assert im.info["xmp"] == MESHY.encode()
    plain = picture("WEBP")
    saved = signs.signed(plain, [{"xmp": MESHY}])
    with Image.open(io.BytesIO(saved)) as im:
        assert im.info["xmp"] == MESHY.encode() and im.tobytes() == Image.open(io.BytesIO(plain)).tobytes()


def test_mixed_xmp_carries_the_identifiers_but_not_private_fields():
    from palladion_materializer import signs

    packet = MESHY.replace('meshy:System=', 'meshy:Prompt="private prompt" meshy:System=').replace(
        '</rdf:RDF>', '<rdf:Description xmlns:g="urn:geo" g:location="private place"/></rdf:RDF>')
    records = signs.picture(picture("JPEG", packet))
    assert "private" not in str(records)
    assert len(records) == 1 and "example-one" in records[0]["xmp"] and "trainedAlgorithmicMedia" in records[0]["xmp"]
    assert signs.picture(signs.signed(picture("PNG"), records)) == records


def test_one_bad_mark_cannot_hide_another_good_one():
    from palladion_materializer import signs

    info = PngImagePlugin.PngInfo()
    info.add_itxt("XML:com.adobe.xmp", "<broken")
    info.add_itxt("AIGC", '{"Label":"1","ContentProducer":"Example"}')
    out = io.BytesIO()
    Image.new("RGB", (1, 1)).save(out, "PNG", pnginfo=info)
    assert signs.picture(out.getvalue()) == [{"AIGC": '{"Label":"1","ContentProducer":"Example"}'}]


def test_resizing_an_image_reference_keeps_its_sign_outside_the_pin(tmp_path):
    from helpers import image

    env = Env(tmp_path)
    source = BlobStore(env.home / "blobs").put_bytes(picture("PNG", MESHY))
    edit = image("edit", conditioning=[{"role": "reference", "source": {"kind": "blob", "blob": source}}])
    m, lock = env.checkout("a", manifest(edit))
    env.materialize(m, lock)
    approve(env, lock, "edit")
    entry = read_lock(lock).assets["edit"]
    pin, = entry["conditioning"]
    assert pin["key"] == source and pin["blob"] != source and "signs" not in pin
    assert entry["media"]["signs"] == [{"xmp": MESHY}]
