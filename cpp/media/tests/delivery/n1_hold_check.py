"""Private Linux test. Run python3 -I n1_hold_check.py in new advisor scratch.

Pin the writer's actual pixels across holds and edits without exposing a test
API. The pins are independent AVFrame headers, not aliases of the writer.
"""
import json
import os
from pathlib import Path
import runpy
import subprocess as sp
import tempfile


DRIVER = r"""
#define N1_BORROW
#include "n1_linked.c"

static AVFrame *pin(N1Writer *w) {
    AVFrame *ref=av_frame_clone(w->f);
    NEED(ref && ref->data[0]==w->f->data[0] && !av_frame_is_writable(w->f));
    return ref;
}

static void held(N1Writer *w, AVFrame *ref, int old_pts, int copies) {
    NEED(ref->pts==old_pts && w->f->pts==(int64_t)w->count-1);
    NEED(ref->data[0]==w->f->data[0] && w->cow==copies);
}

static void detached(N1Writer *w, AVFrame *ref, int copies) {
    NEED(ref->data[0]!=w->f->data[0] && w->cow==copies);
}

int main(int argc, char **argv) {
    NEED(argc==3);
    int fault=atoi(argv[2]);
    N1Writer *w=n1_open(argv[1]);
    uint8_t both[Sites]={1}, first[Sites]={1}, zero[Sites]={0};
    both[Sites-1]=128;
    uint8_t full[2*Page];
    memset(full,17,Page);
    memset(full+Page,39,Page);
    if (fault==1) { n1_lanes(w,0,zero,Sites,NULL,0,NULL,0); return 2; } // no support yet
    n1_push(w,0,both,Sites,full,sizeof(full));
    AVFrame *a=pin(w);
    if (fault==2) n1_lanes(w,1,first,Sites,NULL,0,NULL,0); // missing descriptor
    if (fault==3) n1_patch(w,1,first,Sites,NULL,0); // missing page
    if (fault==4) n1_patch(w,1,zero,Sites,full,4); // payload on hold
    if (fault==5) n1_lanes(w,1,zero,Sites,NULL,0,full,4);
    if (fault==6) n1_patch(w,2,zero,Sites,NULL,0); // gap
    if (fault && fault!=7) return 2;

    n1_lanes(w,1,zero,Sites,NULL,0,NULL,0);
    held(w,a,0,0);
    n1_patch(w,2,zero,Sites,NULL,0);
    held(w,a,0,0);
    const uint32_t lanes[]={1,1u<<31};
    const uint8_t pixels[]={1,2,3,4,5,6,7,8};
    n1_lanes(w,3,both,Sites,lanes,2,pixels,sizeof(pixels));
    detached(w,a,1);
    AVFrame *b=pin(w);
    n1_patch(w,4,zero,Sites,full,0); // non-null empty spans are legal too
    n1_lanes(w,5,zero,Sites,lanes,0,pixels,0);
    held(w,b,3,1);
    memset(full,71,Page);
    n1_patch(w,6,first,Sites,full,Page);
    detached(w,b,2);
    AVFrame *c=pin(w);
    n1_lanes(w,7,zero,Sites,NULL,0,NULL,0);
    held(w,c,6,2);
    n1_push(w,8,zero,Sites,NULL,0); // full empty: must clear BOTH groups
    detached(w,c,3);
    NEED(w->wire.restored==2);
    NEED(!memcmp(w->f->data[0],black,4));
    NEED(!memcmp(w->f->data[0]+(H-1)*w->f->linesize[0]+Pitch-4,black,4));

    // Reintroduce colour. Hold through the default second key and close.
    n1_push(w,9,first,Sites,full,Page);
    AVFrame *d=pin(w);
    for (int i=10;i<N;i++) {
        n1_lanes(w,i,zero,Sites,NULL,0,NULL,0);
        held(w,d,9,3);
    }
    if (fault==7) { n1_patch(w,N,zero,Sites,NULL,0); return 2; }
    n1_close(w);
    // Verify the retained buffers outlive even the encoder.
    NEED(a->pts==0 && b->pts==3 && c->pts==6 && d->pts==9);
    NEED(a->data[0][0]==17 && a->data[0][(H-1)*a->linesize[0]+Pitch-1]==39);
    NEED(!memcmp(b->data[0],(uint8_t[]){3,2,1,4},4));
    NEED(c->data[0][0]==71);
    NEED(!memcmp(c->data[0]+(H-1)*c->linesize[0]+Pitch-4,(uint8_t[]){7,6,5,8},4));
    NEED(d->data[0][0]==71 && d->data[0][(H-1)*d->linesize[0]+Pitch-1]==255);
    av_frame_free(&a); av_frame_free(&b); av_frame_free(&c); av_frame_free(&d);
    return 0;
}
"""


def check():
    here = Path(__file__).resolve().parent
    root = Path(tempfile.gettempdir()).resolve()
    if not root.name.startswith("c12-advisor-stream."):
        raise ValueError("use fresh private scratch")
    tools = Path(os.environ["PALLADION_INSTALL"]) / "bin"
    prefix = (tools / "ffmpeg").resolve().parent.parent
    canvas = runpy.run_path(str(here / "n1_canvas.py"))
    need = canvas["need"]
    with tempfile.TemporaryDirectory(dir=root, prefix="hold-") as tmp:
        base = Path(tmp)
        driver, source, movie = base / "probe", base / "probe.c", base / "out.mkv"
        with source.open("x") as f:
            f.write(DRIVER)
        sp.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", f"-I{prefix}/include",
                f"-I{here}", source, f"-L{prefix}/lib", f"-Wl,-rpath,{prefix}/lib",
                "-lavformat", "-lavcodec", "-lavutil", "-o", driver], check=True)
        sp.run([driver, movie, "0"], check=True)
        for fault in range(1, 8):
            result = sp.run([driver, base / f"bad{fault}.mkv", str(fault)], capture_output=True)
            need(result.returncode == 1 and b"line " in result.stderr,
                 ("wrong rejection", fault, result.returncode, result.stderr[:300]))

        # Independent dense oracle, never shared with the writer. The pinned
        # verifier requires exact RGBA, EOF, extent, clock, count and tags.
        raw = base / "truth.rgba"
        with raw.open("xb") as out:
            bg = bytearray(canvas["BLACK"]) * (1920 * 1080)
            frame = bg.copy()
            for pos in range(15):
                if pos == 8:
                    frame = bg.copy()
                if pos in (0, 6, 9):
                    for y in range(4):
                        at = y * 7680
                        frame[at:at+32] = bytes([17 if pos == 0 else 71]) * 32
                        if pos == 0:
                            end = len(frame) - at
                            frame[end-32:end] = bytes([39]) * 32
                if pos == 3:
                    frame[:4] = bytes((1, 2, 3, 4))
                    frame[-4:] = bytes((5, 6, 7, 8))
                out.write(frame)
        ffmpeg = [tools / "ffmpeg", "-nostdin", "-v", "error", "-xerror", "-filter_threads", "1"]
        canvas["verify"](ffmpeg, tools / "ffprobe", movie, raw)
        packets = json.loads(sp.check_output([tools / "ffprobe", "-v", "error", "-threads", "1",
                                              "-show_entries", "packet=flags", "-of", "json", movie]))
        keys = [i for i, p in enumerate(packets["packets"]) if "K" in p["flags"]]
        need(keys == [0, 12], ("unexpected keys for stock GOP", keys))
        print("PASS retained AVFrame: no hold copies, three isolated mutations, full clear, "
              "15 exact pictures including held key #12; seven malformed holds refused")


if __name__ == "__main__":
    check()
