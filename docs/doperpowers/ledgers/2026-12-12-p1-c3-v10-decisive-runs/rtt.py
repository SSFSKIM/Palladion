"""Unix-socket round trip, length-prefixed frames, as the step stages call and the builders answer would be.
Both ends Python (the daemon end is C++), so this bounds the per-call transport cost from above.
python3 -I rtt.py -> median and p99 microseconds per round trip, per payload size, 3 trials each."""
import os, socket, struct, statistics, sys, tempfile, time
def recvn(s, n):
    b = bytearray()
    while len(b) < n:
        c = s.recv(n - len(b))
        if not c: raise EOFError
        b += c
    return bytes(b)
def serve(path):
    srv = socket.socket(socket.AF_UNIX); srv.bind(path); srv.listen(1)
    c, _ = srv.accept()
    try:
        while True:
            n = struct.unpack("<I", recvn(c, 4))[0]; m = recvn(c, n)
            c.sendall(struct.pack("<I", len(m)) + m)
    except EOFError:
        pass
d = tempfile.mkdtemp(); path = os.path.join(d, "s")
pid = os.fork()
if pid == 0:
    serve(path); os._exit(0)
while not os.path.exists(path): time.sleep(0.01)
s = socket.socket(socket.AF_UNIX); s.connect(path)
print("python", sys.version.split()[0])
for size in (64, 1024, 16384):
    msg = os.urandom(size); res = []
    for trial in range(3):
        ts = []
        for _ in range(5000):
            t0 = time.perf_counter_ns(); s.sendall(struct.pack("<I", size) + msg)
            n = struct.unpack("<I", recvn(s, 4))[0]; recvn(s, n); ts.append(time.perf_counter_ns() - t0)
        ts.sort(); res.append((statistics.median(ts) / 1000, ts[int(len(ts) * .99)] / 1000))
    med = sorted(r[0] for r in res)[1]; p99 = sorted(r[1] for r in res)[1]
    print(f"payload {size:6d} B: round trip median {med:.1f} us, p99 {p99:.1f} us (median of 3 trials x 5000)")
s.close(); os.waitpid(pid, 0); os.unlink(path); os.rmdir(d)
