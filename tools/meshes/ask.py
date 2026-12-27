"""Paid calls to Hi3D, Meshy and Tripo, each written down before it is sent and again when it ends (paid.jsonl), every file kept.

    python3 -I ask.py hi3d mesh crab crab.png [resolution=2048quality shading=0.5 ...]
    python3 -I ask.py meshy mesh crab crab.png [geometry_resolution=2k ...]
    python3 -I ask.py tripo mesh crab crab.png [model_seed=1 ...]
    python3 -I ask.py <service> texture crab-ours crab.png mesh=crab.glb ...
    python3 -I ask.py meshy|tripo rig bear task=<id>|mesh=bear.glb animation_type=quadruped ...     parts, check, balance
    python3 -I ask.py <service> fetch <line's name>        a job that was lost sight of

The keys are read here from ~/.config/claude-secrets and go into headers only. Files land in ~/.local/share/palladion-meshes-compared/got/<service>/<name>/.
"""
import base64
import hashlib
import json
import mimetypes
import sys
import time
import urllib.error
import urllib.request
import uuid
from pathlib import Path

HOME = Path.home() / ".local/share/palladion-meshes-compared"
BOOK = Path(__file__).resolve().parent / "paid.jsonl"
SECRETS = Path.home() / ".config/claude-secrets"
key = lambda name: (SECRETS / name).read_text().strip()  # noqa: E731
A_CREDIT = {"hi3d": .02, "meshy": 20 / 1000, "tripo": .01}  # Meshy: what a credit costs in its plan, to be mended


def call(url, body=None, head=None, method=None, raw=False, wait=120):
    data = body if isinstance(body, (bytes, type(None))) else json.dumps(body).encode()
    head = {"User-Agent": "mesh-study/1", **({"Content-Type": "application/json"} if isinstance(body, dict) else {}), **(head or {})}
    try:
        with urllib.request.urlopen(urllib.request.Request(url, data, head, method=method), timeout=wait) as r:
            got = r.read()
    except urllib.error.HTTPError as e:
        raise SystemExit(f"{e.code} {url.split('?')[0]}: {e.read().decode(errors='replace')[:800]}") from None
    return got if raw else json.loads(got)


def form(fields, files):
    """A multipart body: files as {field: [paths]}."""
    edge, out = uuid.uuid4().hex, b""
    for k, v in fields.items():
        out += f'--{edge}\r\nContent-Disposition: form-data; name="{k}"\r\n\r\n{v}\r\n'.encode()
    for k, paths in files.items():
        for p in paths:
            kind = mimetypes.guess_type(str(p))[0] or "application/octet-stream"
            out += f'--{edge}\r\nContent-Disposition: form-data; name="{k}"; filename="{k}{Path(p).suffix}"\r\nContent-Type: {kind}\r\n\r\n'.encode() + Path(p).read_bytes() + b"\r\n"
    return out + f"--{edge}--\r\n".encode(), {"Content-Type": f"multipart/form-data; boundary={edge}"}


def inline(path):
    kind = "model/gltf-binary" if str(path).endswith(".glb") else mimetypes.guess_type(str(path))[0]
    return f"data:{kind};base64," + base64.b64encode(Path(path).read_bytes()).decode()


def said(text):
    return {"true": True, "false": False}.get(text, int(text) if text.lstrip("-").isdigit() else text)


class Hi3D:
    URL = "https://api.hitem3d.ai/open-api/v1/"

    def __init__(self):
        both = base64.b64encode(f"{key('HI3D_ACCESS_KEY')}:{key('HI3D_SECRET_KEY')}".encode()).decode()
        self.head = {"Authorization": "Bearer " + self.ok(call(self.URL + "auth/token", {}, {"Authorization": "Basic " + both}))["accessToken"]}

    @staticmethod
    def ok(r):
        if str(r.get("code")) != "200":
            raise SystemExit(f"Hi3D: {r.get('code')} {r.get('msg')}")
        return r["data"]

    def send(self, what, pictures, more):
        way = "submit-task"
        if what == "parts":
            way, fields, files = "split/create-task", dict(model="general", level="medium", format=2) | more, {"mesh": [more.pop("mesh")]}
            fields.pop("mesh", None)
        else:
            fields = dict(request_type=2 if what == "texture" else 3, model="hi3dv3.0", resolution="2048quality", format=2, pbr=1) | more
            files = {"images" if len(pictures) == 1 else "multi_images": pictures}
            if what == "texture":
                files["mesh"] = [fields.pop("mesh")]
        body, head = form(fields, files)
        return self.ok(call(self.URL + way, body, self.head | head, wait=600))["task_id"], fields

    def look(self, id, what):
        r = call(self.URL + ("split/" if what == "parts" else "") + f"query-task?task_id={id}", None, self.head)
        if str(r.get("code")) == "50010001":
            return "failed", {}, 0, r
        d = r.get("data") or {}
        return {"success": "done", "failed": "failed"}.get(d.get("state"), "waits"), {"model.glb": d.get("url"), "cover": d.get("cover_url")}, d.get("credits_consumed"), r

    def balance(self):
        return self.ok(call(self.URL + "balance", None, self.head))


class Meshy:
    URL = "https://api.meshy.ai/openapi/v2/"
    WAYS = {"mesh": "image-to-3d", "texture": "retexture", "rig": "rigging", "check": "rigging/check", "parts": "print/split", "walk": "animations", "edit": "model-edit"}

    def __init__(self):
        self.head = {"Authorization": "Bearer " + key("MESHY_API_KEY")}

    def send(self, what, pictures, more):
        body, task, mesh = {}, more.pop("task", None), more.pop("mesh", None)
        if what == "mesh":
            body = dict(image_url=inline(pictures[0]), ai_model="meshy-7.5", texture_model="meshy-7", enable_pbr=True, texture_resolution="4k", target_formats=["glb"], auto_size=True, thumbnail_resolution=1024)
        if what == "texture":
            body = dict(texture_model="meshy-7", enable_pbr=True, texture_resolution="4k", target_formats=["glb"], uv_mode="preserve")
            body |= {"texture_image_url": inline(pictures[0])} if len(pictures) == 1 else {"multiview_image_urls": [inline(p) for p in pictures]}
        if task:
            body["rig_task_id" if what == "walk" else "input_task_id"] = task
        if "action_ids" in more:
            more["action_ids"] = [int(v) for v in str(more["action_ids"]).split(",")]
        if mesh:
            body["model_url"] = inline(mesh)
        body |= more
        return call(self.URL + self.WAYS[what], body, self.head, wait=600)["id"], {k: v for k, v in body.items() if not str(v).startswith(("data:", "['data:"))}

    def look(self, id, what):
        r = call(self.URL + "tasks/" + id, None, self.head)
        files, out = {}, r.get("output") or {}

        def every(v, at):
            for k, x in v.items() if isinstance(v, dict) else enumerate(v) if isinstance(v, list) else ():
                if isinstance(x, str) and x.startswith("http"):
                    files[f"{at}{k}" + Path(x.split("?")[0]).suffix] = x
                else:
                    every(x, f"{at}{k}-")
        every(out, "")
        return {"SUCCEEDED": "done", "FAILED": "failed", "CANCELED": "failed"}.get(r["status"], "waits"), files, r.get("consumed_credits"), r

    def balance(self):
        return call(self.URL + "balance", None, self.head)


class Tripo:
    URL = "https://openapi.tripo3d.ai/v3/"
    WAYS = {"mesh": "generation/image-to-model", "texture": "models/texture", "rig": "animations/rig", "check": "animations/rig-check", "walk": "animations/retarget", "parts": "mesh/segment", "complete": "mesh/complete", "views": "generation/image-to-multiview", "picture": "generation/text-to-image"}

    def __init__(self):
        self.head = {"Authorization": "Bearer " + key("TRIPO_API_KEY")}

    def put(self, path):
        body, head = form({}, {"file": [path]})
        return self.ok(call(self.URL + "files", body, self.head | head, wait=600))["file_token"]

    @staticmethod
    def ok(r):
        if r.get("code") != 0:
            raise SystemExit(f"Tripo: {json.dumps(r)[:600]}")
        return r["data"]

    def send(self, what, pictures, more):
        body, task, mesh = {}, more.pop("task", None), more.pop("mesh", None)
        if what == "mesh":
            body = dict(input=self.put(pictures[0]), model="v3.5-20261108", texture_version="v3.5-20260815", texture_quality="detailed", delight=True, pbr=True, model_seed=1, texture_seed=1, orientation="align_image", auto_size=True)
        elif what == "views":
            body = dict(input=self.put(pictures[0]))
        elif what != "picture":
            body = dict(input=task or self.put(mesh))
        if what == "texture":
            body |= dict(model="v3.5-20260815", texture_quality="detailed", delight=True, pbr=True, texture_seed=1, texture_prompt={"image": self.put(pictures[0])})
        body |= more
        body["external_task_id"] = self.name[:64]
        return self.ok(call(self.URL + self.WAYS[what], body, self.head, wait=600))["task_id"], {k: v for k, v in body.items() if k != "input"}

    def look(self, id, what):
        r = self.ok(call(self.URL + "tasks/" + id, None, self.head))
        files, out = {}, r.get("output") or {}
        for k, v in out.items():
            for i, x in enumerate(v if isinstance(v, list) else [v]):
                x = x.get("url") if isinstance(x, dict) else x
                if isinstance(x, str) and x.startswith("http"):
                    files[f"{k}{'-' + str(i) if isinstance(v, list) else ''}" + Path(x.split("?")[0]).suffix] = x
        return {"success": "done", "failed": "failed", "cancelled": "failed", "banned": "failed", "expired": "failed"}.get(r["status"], "waits"), files, r.get("credits_consumed"), r

    def balance(self):
        return self.ok(call(self.URL + "account/balance", None, self.head))


def book(**line):
    with BOOK.open("a") as f:
        f.write(json.dumps(line, separators=(", ", ": ")) + "\n")


def clean(x):
    """An answer without its signed addresses and pictures: what may stand in a repository."""
    if isinstance(x, dict):
        return {k: clean(v) for k, v in x.items()}
    if isinstance(x, list):
        return [clean(v) for v in x]
    return "(address)" if isinstance(x, str) and x.startswith(("http", "data:")) else x


def fetched(service, who, name, what, id, began):
    folder = HOME / "got" / who / name
    folder.mkdir(parents=True, exist_ok=True)
    while True:
        try:
            state, files, credits, answer = service.look(id, what)
        except (urllib.error.URLError, TimeoutError, ConnectionError) as e:
            print("asked again after", e, flush=True)
            time.sleep(15)
            continue
        if state != "waits":
            break
        time.sleep(8)
    took = time.time() - began
    kept = {}
    (folder / "answer.json").write_text(json.dumps(clean(answer), indent=1))
    for n, url in files.items() if state == "done" else ():
        if url:
            data = call(url, None, None, raw=True, wait=900)
            n = n + (Path(url.split("?")[0]).suffix if "." not in n else "")
            (folder / n).write_bytes(data)
            kept[n] = [len(data), hashlib.sha256(data).hexdigest()[:16]]
    book(at=time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), what="ended", service=who, name=name, task=id, state=state, credits=credits, dollars=round((credits or 0) * A_CREDIT[who], 3), seconds=round(took), files=kept)
    print(who, name, state, credits, "credits", f"{took:.0f} s", {k: v[0] for k, v in kept.items()}, flush=True)


def main():
    who, what, *rest = sys.argv[1:]
    service = {"hi3d": Hi3D, "meshy": Meshy, "tripo": Tripo}[who]()
    if what == "balance":
        return print(json.dumps(service.balance()))
    name = service.name = rest[0]
    if what == "fetch":
        line = [x for x in map(json.loads, BOOK.read_text().splitlines()) if x["service"] == who and x["name"] == name and x["what"] == "taken"][-1]
        return fetched(service, who, name, line["call"], line["task"], time.time())
    pictures, more = [r for r in rest[1:] if "=" not in r], {k: said(v) for k, v in (r.split("=", 1) for r in rest[1:] if "=" in r)}
    if any(x["service"] == who and x["name"] == name for x in (map(json.loads, BOOK.read_text().splitlines()) if BOOK.exists() else ())):
        raise SystemExit(f"{who} {name} is in the book already: take another name, or `fetch`")
    book(at=time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), what="sent", service=who, name=name, call=what)
    began = time.time()
    id, asked = service.send(what, pictures, more)
    book(at=time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), what="taken", service=who, name=name, call=what, task=id, asked=clean(asked))
    print(who, name, id, flush=True)
    fetched(service, who, name, what, id, began)


if __name__ == "__main__":
    main()
