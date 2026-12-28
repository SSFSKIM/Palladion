"""tools/tail.py: takes that end in a cut-off breath after a silence; `spoon` has one (sounds/spoon_tail.wav is that breath turned over, which takes it out)."""
import array, glob, json, math, os, wave
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
seen = {}
for l in sorted(glob.glob("film.*.lock/assets/*.json")):
    j = json.load(open(l))
    if "speech" not in j: continue
    b = j["blob"][7:]; p = next((q for q in (f"../../palladion/blobs/sha256/{b[:2]}/{b}",) if os.path.exists(q)), None)
    if not p: print("no blob", l); continue
    w = wave.open(p); r = w.getframerate(); x = array.array("h", w.readframes(w.getnframes())); k = r//100
    d = [20*math.log10(max(1, (sum(v*v for v in x[i:i + k])/k)**.5)/32768) for i in range(0, len(x) - k + 1, k)]
    end = int(j["speech"]["words"][-1]["t1"]/705600000*100); after = d[end:]
    low = next((i for i, v in enumerate(after) if v < -65), None)
    if low is not None and max(after[low:], default=-99) > -58: print(l, "loudest after the silence", round(max(after[low:])), "dB at", round((end + low + after[low:].index(max(after[low:])))/100, 2), "of", round(len(x)/r, 2))
    if l.endswith("/spoon.json"):
        i = int(.965*r); o = wave.open("sounds/spoon_tail.wav", "wb"); o.setnchannels(1); o.setsampwidth(2); o.setframerate(r)
        o.writeframes(array.array("h", [0]*i + [-v for v in x[i:]]).tobytes()); o.close()
