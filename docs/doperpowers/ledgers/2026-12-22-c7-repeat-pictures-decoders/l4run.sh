#!/usr/bin/env bash
# Under the machine's measurement lock: NVENC encodes of the synthetic clip, then NVDEC decodes of every file to per-frame MD5s.
set -u; cd "$(dirname "$0")/.."; export C7=$PWD FF=$PWD/linux-tools/bin/ffmpeg NVCEIL=$PWD/nvceil
date -u; nvidia-smi --query-gpu=name,driver_version --format=csv,noheader
timeout 420 python3 tool/build.py nvhevc nvav1 || echo BUILD FAILED
rm -f tmp/*.yuv; date -u; mkdir -p nvdec
dec() { timeout 60 $FF -v error $2 -i $1 -map 0:v:0 -fps_mode passthrough -vf "$3" -pix_fmt nv12 -f framemd5 nvdec/$(basename $1).$4.md5 2> nvdec/$(basename $1).$4.err || echo "rc $? $1 $4"; }
end=$((SECONDS+300))
for f in files/${ONLY:-}*.mp4; do
  [ $SECONDS -lt $end ] || { echo "out of time at $f"; break; }
  case $f in *svt*|*av1*) c=av1_cuvid;; *) c=hevc_cuvid;; esac
  dec $f "-hwaccel cuda -hwaccel_output_format cuda" hwdownload,format=nv12 cuda
  dec $f "-c:v $c" format=nv12 cuvid
done
date -u
