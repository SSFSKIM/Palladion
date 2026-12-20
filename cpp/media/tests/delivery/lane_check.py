"""Private receiver test. Run with -I and a fresh TMPDIR, not a gate job."""
from pathlib import Path
import os
import subprocess
import tempfile

SOURCE = r"""
#include "n1_borrow.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    N1Writer *w = n1_open(argv[1]);
    int bad = atoi(argv[2]);
    uint8_t mask[8100] = {1};
    mask[8099] = 128;
    uint8_t full[256];
    memset(full, 17, 128);
    memset(full+128, 39, 128);
    n1_push(w, 0, mask, sizeof mask, full, sizeof full);
    uint32_t lanes[] = {0x180u, 1u<<31};
    const uint8_t pixels[] = {1,2,3,4, 5,6,7,8, 9,10,11,12};
    if (bad == 1) { lanes[0] = 0; lanes[1] = 7; } // same total bytes
    if (bad == 2) mask[0] = 2; // same population, outside support
    n1_lanes(w, 1, mask, sizeof mask, lanes, bad == 3 ? 1 : 2,
             pixels, bad == 4 ? 8 : bad == 5 ? 16 : sizeof pixels);
    if (bad) return 2;
    memset(mask, 0, sizeof mask);
    n1_lanes(w, 2, mask, sizeof mask, NULL, 0, NULL, 0);
    mask[0] = 1; // Full update restores the last group, held lanes included.
    n1_push(w, 3, mask, sizeof mask, full, 128);
    mask[0] = 0;
    for (int i=4;i<15;++i) n1_lanes(w, i, mask, sizeof mask, NULL, 0, NULL, 0);
    n1_close(w);
    return 0;
}
"""


def check():
    here = Path(__file__).resolve().parent
    root = Path(tempfile.gettempdir()).resolve()
    if not root.name.startswith("c12-advisor-stream."):
        raise ValueError("use fresh private scratch")
    tools = Path(os.environ["PALLADION_INSTALL"])
    prefix = (tools / "bin/ffmpeg").resolve().parent.parent
    driver = root / "lane-test"
    with (root / "lane.c").open("x") as f:
        f.write(SOURCE)
    subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-DN1_BORROW",
                    f"-I{prefix}/include", f"-I{here}", root / "lane.c", here / "n1_linked.c",
                    f"-L{prefix}/lib", f"-Wl,-rpath,{prefix}/lib",
                    "-lavformat", "-lavcodec", "-lavutil", "-o", driver], check=True)
    movie = root / "test.mkv"
    subprocess.run([driver, movie, "0"], check=True)
    for bad in range(1, 6):
        ret = subprocess.run([driver, root / f"bad{bad}.mkv", str(bad)])
        if ret.returncode != 1:
            raise AssertionError((bad, ret.returncode))
    width = 1920
    black = bytes([0,0,0,255])
    frame = bytearray(black * (width * 1080))

    def page(x, y, pixel):
        for j in range(4):
            i = ((y+j)*width+x)*4
            frame[i:i+32] = pixel*8

    page(0, 0, bytes([17])*4)
    page(1912, 1076, bytes([39])*4)
    with subprocess.Popen([tools / "bin/ffmpeg", "-v", "error", "-xerror", "-nostdin",
                           "-threads", "1", "-filter_threads", "1", "-i", movie,
                           "-pix_fmt", "rgba", "-f", "rawvideo", "-threads", "1", "pipe:1"],
                          stdout=subprocess.PIPE) as proc:
        for pos in range(15):
            if pos == 1:
                frame[28:32] = bytes([1,2,3,4])
                frame[4*width:4*width+4] = bytes([5,6,7,8])
                frame[-4:] = bytes([9,10,11,12])
            if pos == 3:
                page(0, 0, bytes([17])*4)
                page(1912, 1076, black)
            if proc.stdout.read(len(frame)) != frame:
                raise AssertionError(f"decoded mismatch at position {pos}")
        if proc.stdout.read(1) or proc.wait():
            raise AssertionError("extra bytes or decode failure")
    print("PASS exact 15-frame lane restore, alpha, holds; 5 malformed inputs rejected")


if __name__ == "__main__":
    check()
