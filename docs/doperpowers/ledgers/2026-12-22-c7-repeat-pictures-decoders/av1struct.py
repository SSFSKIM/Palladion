"""Structure of the AV1 files: temporal units, re-shown frames and what they show, level, header rate."""
import sys, os, subprocess
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import av1
FF = os.environ["FF"]
for f in sys.argv[1:]:
    t = f"tmp/{os.path.basename(f)}.ivf"; subprocess.run([FF, "-v", "error", "-y", "-i", f, "-map", "0:v:0", "-c", "copy", t], check=True)
    _, tus = av1.read_ivf(open(t, "rb").read()); os.remove(t); seq, infos = av1._analyse(tus); kind = [None] * 8; bad = shown = hidden = keyshow = 0; run = best = 0
    for ti in infos:
        for fh, _ in ti.frames:
            if fh.show_existing: shown += 1; bad += kind[fh.idx] is None; keyshow += kind[fh.idx] == av1.KEY_FRAME; run += 1; best = max(best, run); continue
            run = 0; hidden += not fh.show_frame
            for s in range(8):
                if fh.refresh >> s & 1: kind[s] = fh.frame_type
    lv = subprocess.run([FF.replace("ffmpeg", "ffprobe"), "-v", "error", "-select_streams", "v", "-show_entries", "stream=level", "-of", "csv=p=0", f], capture_output=True, text=True).stdout.strip(",\n")
    print(os.path.basename(f), f"units {len(tus)} coded {sum(len(i.frames) for i in infos) - shown} hidden {hidden} re-shown {shown} longest run of re-shows {best} empty slot shown {bad} key frame re-shown {keyshow} seq_level_idx {lv} headers per second 60 (limit at 4.0 and 4.1: 300) timing/decoder model {seq['decoder_model_info']}", flush=True)
