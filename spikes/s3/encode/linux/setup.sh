#!/bin/bash
# Prerequisites of the encode harness on a Linux host with the L4's layout, idempotent. Run on the host from
# ~/<S3_L4_DIR>/src (tools/l4.sh syncs it there):  src/encode/linux/setup.sh
# Installs nothing system-wide. Fetches FFmpeg's nv-codec-headers (headers only: NVENC API and the CUDA driver API,
# loaded at run time with dlopen) at tag n13.0.19.1 = NVENC API 13.0, the newest the L4's driver 580 accepts (a newer
# driver accepts older API versions), into ~/<S3_L4_DIR>/third, and checks what the harness needs at run time.
set -e
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"   # ~/<S3_L4_DIR>
mkdir -p "$ROOT/third"
if [ ! -f "$ROOT/third/nv-codec-headers/include/ffnvcodec/nvEncodeAPI.h" ]; then
  git clone -q https://github.com/FFmpeg/nv-codec-headers.git "$ROOT/third/nv-codec-headers"
  git -C "$ROOT/third/nv-codec-headers" checkout -q n13.0.19.1
fi
ok=1
for l in libcuda.so.1 libnvidia-encode.so.1 libnvidia-ml.so.1; do
  ldconfig -p | grep -q "$l" || { echo "setup: missing $l (NVIDIA driver)"; ok=0; }
done
[ -x "$HOME/ffmpeg/bin/ffmpeg" ] || { echo "setup: missing ~/ffmpeg/bin/ffmpeg (decoding for --verify)"; ok=0; }
[ -f "$HOME/s3/w3d.bin" ] || { echo "setup: missing ~/s3/w3d.bin (the W-3d workload)"; ok=0; }
[ -f "$HOME/sdk/1.4.363.1/setup-env.sh" ] || { echo "setup: missing the LunarG SDK in ~/sdk/1.4.363.1"; ok=0; }
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
cat > "$T/nvencver.c" <<'C'
#include <dlfcn.h>
#include <stdio.h>
int main(void) { void* h = dlopen("libnvidia-encode.so.1", RTLD_NOW); if (!h) return 1;
  int (*f)(unsigned*) = (int (*)(unsigned*))dlsym(h, "NvEncodeAPIGetMaxSupportedVersion"); unsigned v = 0; f(&v);
  printf("setup: driver accepts NVENC API up to %u.%u\n", v >> 4, v & 15); return (v >> 4) * 16 + (v & 15) < 13 * 16 ? 1 : 0; }
C
gcc "$T/nvencver.c" -o "$T/nvencver" -ldl && "$T/nvencver" || { echo "setup: NVENC API 13.0 not available"; ok=0; }
[ $ok = 1 ] && echo "setup: ok ($ROOT/third/nv-codec-headers at $(git -C "$ROOT/third/nv-codec-headers" describe --tags))"
[ $ok = 1 ]
