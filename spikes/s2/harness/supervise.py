"""External watchdog for the S2 typesetting worker.

Feeds one string at a time to `s2 worker` (JSONL over pipes). Per string: a wall-clock
timeout (kill -9 + restart on expiry), crash detection (EOF / abnormal exit, including the
worker's own allocation-limit abort), and panic capture (the worker catches unwinding
panics and keeps serving). After every hang, crash or panic the restarted (or surviving)
worker must typeset a known-good string before the run continues.

usage: supervise.py IN.jsonl OUT.jsonl [--native] [--items] [--timeout S]
IN lines: {"id": ..., "tex": ...}
"""
import json, os, select, subprocess, sys, time

BIN = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../typeset/target/release/s2")
KNOWN_GOOD = r"x^2 + y^2 = z^2"


class Worker:
    def __init__(self):
        self.p = subprocess.Popen([BIN, "worker"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=open(os.path.join(LOGDIR, "worker-stderr.log"), "ab"),
                                  bufsize=0)
        self.buf = b""
        t = time.monotonic()
        line = self.readline(60)
        assert line and json.loads(line).get("ready"), "worker failed to start"
        self.start_s = time.monotonic() - t
        self.init_us = json.loads(line)["init_us"]

    def readline(self, timeout):
        deadline = time.monotonic() + timeout
        while b"\n" not in self.buf:
            left = deadline - time.monotonic()
            if left <= 0:
                return None  # timeout
            r, _, _ = select.select([self.p.stdout], [], [], left)
            if r:
                chunk = os.read(self.p.stdout.fileno(), 1 << 20)
                if not chunk:
                    return b""  # EOF: crashed
                self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        return line

    def ask(self, req, timeout):
        t = time.monotonic()
        try:
            self.p.stdin.write((json.dumps(req) + "\n").encode())
        except BrokenPipeError:
            return "crash", None, 0.0
        line = self.readline(timeout)
        dt = time.monotonic() - t
        if line is None:
            return "hang", None, dt
        if line == b"":
            self.p.wait()
            return "crash", None, dt
        return "ok", json.loads(line), dt

    def kill(self):
        try:
            self.p.kill()
        except ProcessLookupError:
            pass
        self.p.wait()


def stderr_tail():
    with open(os.path.join(LOGDIR, "worker-stderr.log"), "rb") as f:
        f.seek(0, 2)
        n = f.tell()
        f.seek(max(0, n - 2000))
        return f.read().decode("utf-8", "replace")[-800:]


def main():
    global LOGDIR
    a = sys.argv
    inp, outp = a[1], a[2]
    native = "--native" in a
    items = "--items" in a
    evict = "--evict" in a
    ext = "--ext" in a
    timeout = float(a[a.index("--timeout") + 1]) if "--timeout" in a else 10.0
    LOGDIR = os.path.dirname(os.path.abspath(outp))
    w = Worker()
    restarts, events = 0, []
    with open(inp) as fin, open(outp, "w") as fout:
        for line in fin:
            req = json.loads(line)
            st, resp, dt = w.ask({"id": req["id"], "tex": req["tex"], "native": native, "items": items, "evict": evict, "ext": ext}, timeout)
            rec = {"id": req["id"], "rt_s": round(dt, 6)}
            recheck = False
            if st == "ok":
                if "panic" in resp:
                    rec.update(status="panic", error=resp["panic"])
                    recheck = True
                else:
                    r = resp["r"]
                    rec.update(status="ok" if r["ok"] else r["stage"] + "_error", r=r)
            else:
                rec.update(status=st, stderr=stderr_tail() if st == "crash" else None,
                           exit=w.p.returncode)
                w.kill()
                w = Worker()
                restarts += 1
                recheck = True
            if recheck:
                st2, resp2, _ = w.ask({"id": "known-good", "tex": KNOWN_GOOD, "native": native}, timeout)
                good = st2 == "ok" and "r" in resp2 and resp2["r"]["ok"]
                rec["known_good_after"] = good
                events.append({"id": req["id"], "status": rec["status"], "known_good_after": good})
                if not good:
                    w.kill(); w = Worker(); restarts += 1
            fout.write(json.dumps(rec) + "\n")
    w.kill()
    print(json.dumps({"restarts": restarts, "events": events}))


if __name__ == "__main__":
    main()
