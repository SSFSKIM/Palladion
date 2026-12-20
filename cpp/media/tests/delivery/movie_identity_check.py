"""Private CPU falsifier, not an encode job. Python 3.10+, pinned ffmpeg/ffprobe.

python3 -I movie_identity_check.py cue.json  # from 5d368fba1:perf/c11/
No cache, daemon, publication, persistent approval record or hardware input.
"""
from collections import Counter
from dataclasses import replace
from fractions import Fraction
from hashlib import sha256
import json
import os
from pathlib import Path
import subprocess as sp
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from movie_identity import Approval, Request, Refusal, admit, copied, stretches

W, H, FPS, N = 96, 64, 30, 331
BIN = Path(os.environ["PALLADION_INSTALL"]) / "bin"
TAGS = ["-color_primaries", "bt709", "-color_trc", "iec61966-2-1"]


def need(ok, reason):
    if not ok:
        raise ValueError(reason)


def refused(reason, fn):
    try:
        fn()
    except Refusal as exc:
        need(str(exc) == reason, ("wrong refusal", reason, str(exc)))
        return
    raise ValueError(("incorrectly admitted", reason))


def cue_negative(path):
    # The recorded CPU commitments prove DIFFERENCE, never admission.
    info = json.loads(path.read_bytes())
    a, b = (info["cpu"][k] for k in ("first", "edit"))
    need(info["name"] == "unroll" and info["frames"] == N and info["fps"] == FPS, "wrong cue")
    need(all((r["positions"], r["distinct"], r["runs"], r["schema_version"]) == (331,104,104,34)
             for r in (a,b)), "wrong cue inventory")
    need((a["key_digest"], b["key_digest"]) == (
        "38159ede0e8a91a7c886914456b3cd8f8b8641ad7e3ddd4947fd55cb3b40f040",
        "a17a709bdc43aa0541f1628d164ea586f4e876c98a97a0bb3572d87efd5b3500"), "wrong CPU keys")
    need(info["movement"] == dict(first=71, last=145, changed=75, moved=55, new_distinct=0),
         "different movement evidence")
    # cue.py:11-17 supplies the exact unequal interval. No invented keys.
    need(a["key_digest"] != b["key_digest"], "no ordered rejection witness")
    move = info["movement"]
    differs = [move["first"] <= i <= move["last"] for i in range(N)]
    need(sum(differs) == move["changed"], "gap inside changed interval")
    plan = stretches(differs, list(range(0, N, 60)))
    need(plan == [(0,60,True), (60,180,False), (180,331,True)], plan)
    # Without additional certified resets there may be no usable unit.
    need(stretches(differs, [0]) == [(0,N,False)], "assumed a random-access boundary")
    refused("boundaries", lambda: stretches(differs, [0,60,60]))
    print("RECORDED Linux CPU cue: reject whole movie, 75 changed, no new key. "
          "Conditional fixed closed 60: 211 reusable, 120 fresh. No device or packet evidence.")


def token(value):
    return sha256(str(value).encode()).hexdigest()


def pixels(label):
    # A different RGBA image for every synthetic key; not scene pixels.
    return bytes((label, 255-label, label ^ 85, 128+label)) * (W*H)


def tool(name, *args, data=b""):
    p = sp.run([BIN / name, "-v", "error", *args], input=data, capture_output=True)
    need(not p.returncode and not p.stderr, (name, p.returncode, p.stderr[:400]))
    return p.stdout


def encode(path, labels):
    tool("ffmpeg", "-nostdin", "-n", "-xerror", "-filter_threads", "1",
         "-f", "rawvideo", "-pix_fmt", "rgba", "-s", f"{W}x{H}", "-framerate", str(FPS),
         "-threads", "1", *TAGS, "-i", "pipe:0", "-c:v", "ffv1", "-threads", "1",
         "-level", "3", "-pix_fmt", "bgra", *TAGS, "-f", "matroska", path,
         data=b"".join(map(pixels, labels)))


def inspect(path, labels):
    # A key flag proposes a boundary. A NEW decoder on the isolated file
    # must still reproduce every expected pixel, including the first.
    probe = json.loads(tool("ffprobe", "-threads", "1", "-show_packets", "-show_streams", "-show_format",
                            "-show_data_hash", "sha256", "-of", "json", path))
    stream, = probe["streams"]
    fields = dict(codec_name="ffv1", width=W, height=H, pix_fmt="bgra", time_base="1/1000",
                  avg_frame_rate="30/1", field_order="progressive",
                  color_primaries="bt709", color_transfer="iec61966-2-1")
    need(all(stream.get(k) == v for k,v in fields.items()), stream)
    need(abs(Fraction(probe["format"]["duration"]) - Fraction(len(labels),FPS)) < Fraction(1,1000),
         ("wrong end",path.name))
    packets = probe["packets"]
    need(len(packets) == len(labels) and packets[0]["flags"].startswith("K"), "not closed")
    for i, p in enumerate(packets):
        need(p["stream_index"] == 0 and p["pts"] == p["dts"] == round(Fraction(1000*i, FPS)),
             ("clock", path.name, i))
    raw = tool("ffmpeg", "-nostdin", "-xerror", "-filter_threads", "1", "-threads", "1",
               "-err_detect", "explode", "-i", path, "-map", "0:v:0", "-fps_mode", "passthrough",
               "-pix_fmt", "rgba", "-threads", "1", "-f", "rawvideo", "pipe:1")
    if raw != b"".join(map(pixels, labels)):
        raise Refusal("decoded pixels")
    return (stream["extradata_hash"], [p["data_hash"] for p in packets],
            [i for i,p in enumerate(packets) if p["flags"].startswith("K")])


def check_parts(root, a, b, old):
    # Plan from the donor alone. No key-placement override. The new
    # full encode comes last and can falsify the assembled result.
    plan = stretches([x != y for x,y in zip(a,b,strict=True)], old[2])
    need(any(not keep for _,_,keep in plan) and any(keep for _,_,keep in plan), "degenerate plan")
    cuts = ",".join(str(start) for start,_,_ in plan[1:])
    tool("ffmpeg", "-nostdin", "-n", "-xerror", "-threads", "1", "-i", root/"before.mkv",
         "-map", "0:v:0", "-c:v", "copy", "-f", "segment", "-segment_frames", cuts,
         "-reset_timestamps", "1", root/"before-%03d.mkv")
    listing, expected_packets = [], []
    for j,(lo,hi,keep) in enumerate(plan):
        piece = root/f"before-{j:03d}.mkv"
        if not keep:
            # An intact, independently decodable but stale group is wrong.
            refused("decoded pixels", lambda: inspect(piece,b[lo:hi]))
            piece = root/f"repair-{j:03d}.mkv"
            encode(piece,b[lo:hi])
        private, payloads, keys = inspect(piece,b[lo:hi])
        need(private==old[0], "configuration mismatch")
        need(keys==[k-lo for k in old[2] if lo<=k<hi], "reset schedule changed")
        if keep:
            need(payloads==old[1][lo:hi], "donor packets changed")
        expected_packets.extend(payloads)
        listing.append(f"file {piece.name}\n")
        if hi!=N:
            # Keep this miniature strict: no accumulated re-rounding.
            need((hi-lo)*1000 % FPS == 0, "cut not aligned to millisecond clock")
            ms = (hi-lo)*1000//FPS
            listing.append(f"duration {ms//1000}.{ms%1000:03d}\n")
    manifest = root/"cuts.txt"
    manifest.write_text("".join(listing))
    joined = root/"joined.mkv"
    tool("ffmpeg", "-nostdin", "-n", "-xerror", "-threads", "1", "-f", "concat",
         "-safe", "1", "-i", manifest, "-map", "0:v:0", "-c:v", "copy", "-f", "matroska", joined)
    result = inspect(joined,b)
    need(result==(old[0],expected_packets,old[2]), "join changed packets or resets")
    encode(root/"after.mkv",b)
    need(result==inspect(root/"after.mkv",b), "join vs fresh whole encode")
    print("SYNTHETIC FFV1 closed stretches (lo,hi,from_old)", plan,
          "fresh positions",sum(hi-lo for lo,hi,keep in plan if not keep),
          "independent piece and joined decode, packet match vs fresh full control PASS")


def transcript(labels):
    return dict(render_epoch=token("epoch"), preset_key=token("preset"), frames=[
        dict(frame={"v":1,"frame":i}, index=i, within=[], frame_key=token(("frame",k)),
             render_key=token(("render",k))) for i,k in enumerate(labels)])


def dump(obj):
    return json.dumps(obj, sort_keys=True, separators=(",",":")).encode()


def digest(data):
    return sha256(data).hexdigest()


def synthetic(root):
    # Explicitly synthetic run lengths from test_cue_revision.py:84-85.
    a = list(range(50)) + [49]*21 + list(range(50,103)) + [103]*207
    b = list(range(50)) + [49]*43 + list(range(50,103)) + [103]*185
    need(len(a)==len(b)==N and a[70:125]==b[92:147] and
         [i for i in range(N) if a[i]!=b[i]]==list(range(71,146)), "synthetic cue shape")
    donor = root/"before.mkv"
    encode(donor, a)
    old = inspect(donor,a)
    keys = transcript(a)
    meta = dump(dict(format="palladion.encode/0", sink="readback", rate="30/1", width=W, height=H,
                     render_epoch=keys["render_epoch"], preset_key=keys["preset_key"], frames=[
                         dict(frame=i, render_key=r["render_key"],
                              source="reused" if i and a[i-1]==a[i] else "rendered")
                         for i,r in enumerate(keys["frames"])]))
    # Only the fixture creates its own prior approval, from a checked file.
    profile = token(("SYNTHETIC","ffv1-v3-bgra","threads=1",TAGS,old[0],"pinned-9.1"))
    approved = Approval(digest(meta),digest(donor.read_bytes()),donor.stat().st_size,profile)
    query = Request(digest(dump(keys)),profile,"readback",W,H,"30/1",N,
                    "approved-silent-video","detached-copy",())
    def match(req=query, ks=keys, manifest=meta):
        return admit(approved,manifest,req,dump(ks))

    # The donor acquisition source does not become the revision's source.
    match()
    other = transcript(a)
    other["frames"][0]["within"] = ["different nonvisual label"]
    match(replace(query,keys_sha256=digest(dump(other))),other)
    for change, reason in [
        (dict(intent="encode"),"intent"), (dict(owner="replace-donor"),"ownership"),
        (dict(owner="shared-hardlink"),"ownership"), (dict(effects=("cache-write",)),"effects"),
        (dict(effects=("sidecar",)),"effects"), (dict(effects=("audio",)),"effects"),
        (dict(profile=token("different encoder settings")),"profile"),
        (dict(rate="60/1"),"timing"), (dict(count=N-1),"timing"),
        (dict(sink="hardware"),"format"), (dict(width=W*2),"format")]:
        refused(reason, lambda: match(replace(query,**change)))
    refused("approval",lambda: match(manifest=meta+b" "))
    refused("transcript",lambda: match(ks=transcript(b)))
    for field in ("render_epoch","preset_key"):
        altered = dict(keys,**{field:token("other")})
        refused("domain",lambda: match(replace(query,keys_sha256=digest(dump(altered))),altered))
    swapped = a.copy()
    swapped[71],swapped[72] = swapped[72],swapped[71]
    need(Counter(a)==Counter(swapped) and set(a)==set(b), "invalid controls")
    for labels in (b, swapped):
        altered = transcript(labels)
        refused("ordered keys",lambda: match(replace(query,keys_sha256=digest(dump(altered))),altered))
    missing = transcript(a[:-1])
    refused("timing",lambda: match(replace(query,keys_sha256=digest(dump(missing))),missing))
    bad_index = transcript(a)
    bad_index["frames"][1]["index"]=0
    refused("positions",lambda: match(replace(query,keys_sha256=digest(dump(bad_index))),bad_index))
    # No trust transfer from a stale sidecar to a differently timed movie.
    stale = json.loads(meta)
    stale["frames"][1]["render_key"] = stale["frames"][0]["render_key"]
    refused("approval", lambda: match(manifest=dump(stale)))

    # A copy is made only inside this disposable test; never export or
    # hardlink the donor. A second byte source must not inherit the seal.
    with copied(approved,meta,query,dump(keys),donor,root) as out:
        need(not out.samefile(donor) and inspect(out,a)==old, "copy mismatch")
        out.write_bytes(b"edit the scratch copy")
        need(digest(donor.read_bytes())==approved.movie_sha256, "mutated donor")
    need(not out.exists(), "copy escaped scope")
    fake = root/"wrong.mkv"
    data = bytearray(donor.read_bytes())
    data[-1] ^= 1
    fake.write_bytes(data)
    def wrong_file():
        with copied(approved,meta,query,dump(keys),fake,root):
            raise ValueError("substituted file accepted")
    refused("artifact",wrong_file)
    print("SYNTHETIC whole FFV1: detached copy, order, multiplicity, ownership, obligations, "
          "profile, timing and substitution checks PASS")
    check_parts(root,a,b,old)


if __name__ == "__main__":
    if len(sys.argv)!=2:
        raise SystemExit(__doc__)
    cue_negative(Path(sys.argv[1]))
    with TemporaryDirectory(prefix="identity-",dir=Path(os.environ["TMPDIR"]).resolve(strict=True)) as tmp:
        synthetic(Path(tmp))
