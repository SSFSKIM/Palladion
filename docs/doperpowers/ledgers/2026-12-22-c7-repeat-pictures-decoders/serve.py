"""Local test server: the page, the files with byte ranges, per-file sample tables, and a sink for results (one JSON line each)."""
import http.server, json, os, re, struct, subprocess, base64, sys, functools
R = os.path.expanduser("~/.local/share/c7-repeats")
def seeks(seq):
    """Into the middle of each run, its first and last frame, just after it, and backwards out of it."""
    runs, i = [], 0
    while i < len(seq):
        j = i
        while j + 1 < len(seq) and seq[j + 1] == seq[i]: j += 1
        runs.append((i, j)); i = j + 1
    out = []
    for a, b in [r for r in runs if r[1] > r[0]]:
        out += [(a + b) // 2, a, b] + ([b + 1] if b + 1 < len(seq) else []) + [b, a] + ([a - 1] if a else []) + [(a + b) // 2] + ([a - 1] if a else [])
    if len(seq) > 600: out += [100, 660, 400, 300, 200, 40, 29, 690, 691, 720, 0]
    return out
@functools.lru_cache(None)
def meta(f):
    p = f"{R}/files/{f}"; j = json.load(open(p.rsplit(".", 2)[0] + ".json"))
    pk = json.loads(subprocess.run(["/opt/homebrew/bin/ffprobe", "-v", "error", "-select_streams", "v", "-show_entries", "packet=pts_time,pos,size,flags", "-of", "json", p], capture_output=True, text=True).stdout)["packets"]
    data = open(p, "rb").read(); box = b"hvcC" if j["kind"] == "hevc" else b"av1C"
    i = data.index(box); n = struct.unpack(">I", data[i - 4:i])[0]; cfg = data[i + 4:i - 4 + n]
    if j["kind"] == "hevc":
        prof = cfg[1] & 31; compat = int("{:032b}".format(struct.unpack(">I", cfg[2:6])[0])[::-1], 2); lvl = cfg[12]
        codec = f"hvc1.{prof}.{compat:X}.{'H' if cfg[1] & 32 else 'L'}{lvl}.B0"
    else: codec = f"av01.{cfg[1] >> 5}.{cfg[1] & 31:02d}M.08"
    return {"codec": codec, "description": base64.b64encode(cfg).decode() if j["kind"] == "hevc" else None, "seeks": seeks(j["seq"]),
            "samples": [[int(k["pos"]), int(k["size"]), round(float(k["pts_time"]) * 60), "K" in k["flags"]] for k in pk]}
class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass
    def send(self, code, body, ct, extra=()):
        self.send_response(code); self.send_header("Content-Type", ct); self.send_header("Content-Length", str(len(body))); self.send_header("Cache-Control", "no-store")
        for k, x in extra: self.send_header(k, x)
        self.end_headers()
        if self.command != "HEAD": self.wfile.write(body)
    def do_HEAD(self): self.do_GET()
    def do_GET(self):
        u = self.path.split("?")[0]
        try:
            if u.startswith("/meta/"): return self.send(200, json.dumps(meta(os.path.basename(u))).encode(), "application/json")
            if u.startswith("/files/"):
                d = open(f"{R}/files/{os.path.basename(u)}", "rb").read(); m = re.match(r"bytes=(\d+)-(\d*)", self.headers.get("Range") or "")
                if m:
                    a = int(m[1]); b = min(int(m[2]) if m[2] else len(d) - 1, len(d) - 1)
                    return self.send(206, d[a:b + 1], "video/mp4", [("Content-Range", f"bytes {a}-{b}/{len(d)}"), ("Accept-Ranges", "bytes")])
                return self.send(200, d, "video/mp4", [("Accept-Ranges", "bytes")])
            if u.endswith(".html"): return self.send(200, open(f"{R}/page/{os.path.basename(u)}", "rb").read(), "text/html")
        except (BrokenPipeError, ConnectionResetError): return
        self.send(404, b"", "text/plain")
    def do_POST(self):
        b = self.rfile.read(int(self.headers["Content-Length"])); j = json.loads(b)
        open(f"{R}/results/{j['tag']}.jsonl", "ab").write(b + b"\n"); self.send(200, b"ok", "text/plain")
        print(j["tag"], j.get("file"), j.get("test"), "done" if j.get("done") else "", flush=True)
if __name__ == "__main__":
    os.makedirs(R + "/results", exist_ok=True); http.server.ThreadingHTTPServer(("127.0.0.1", 8917), H).serve_forever()
