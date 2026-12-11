#!/usr/bin/env bash
# Builds the encode-ceiling spike's Linux x86_64 tool set from scratch: a static-codec
# ffmpeg/ffprobe (libx264, libx265 8+10-bit, libsvtav1, libdav1d, libvmaf, and NVENC/NVDEC/CUVID
# through ffnvcodec, which loads the driver's libraries at run time, so no CUDA SDK), Netflix's
# `vmaf` CLI, and the VMAF models. Built and checked on Ubuntu 22.04 (glibc 2.35, gcc 11.4).
#
#   build_linux_tools.sh PREFIX [WORKDIR]
#
# PREFIX must not exist or be empty; it receives bin/{ffmpeg,ffprobe,vmaf},
# share/vmaf/model/*.json and share/encodeceiling/BUILD-INFO. WORKDIR (default PREFIX-build)
# holds the downloads, the build-only tools (cmake, ninja, meson), the codec libraries' static
# install and the build trees; it can be deleted afterwards. Environment: JOBS and LOAD (default
# 24 each: parallel jobs and the load-average limit every make/ninja gets), DL_DIR (download
# cache, default WORKDIR/dl). Host needs: gcc/g++, make, nasm >= 2.14, python3, curl, tar, bzip2,
# xz, unzip, xxd, pkg-config, zlib headers. Every download is checked against its sha256 below.
#
# The codec libraries are linked statically; the binaries keep only glibc, libstdc++, libgcc_s
# and libz dynamic (all present on any Ubuntu 22.04). The build is GPL (x264, x265).
set -euo pipefail

PREFIX=${1:?usage: build_linux_tools.sh PREFIX [WORKDIR]}
PREFIX=$(realpath -m "$PREFIX")
WORK=$(realpath -m "${2:-$PREFIX-build}")
JOBS=${JOBS:-24}
LOAD=${LOAD:-24}
DL=${DL_DIR:-$WORK/dl}

if [ -e "$PREFIX" ] && [ -n "$(ls -A "$PREFIX")" ]; then
  echo "build_linux_tools.sh: $PREFIX exists and is not empty" >&2; exit 2
fi

# name | url | sha256
SOURCES=(
  "nv-codec-headers-13.0.19.1.tar.gz|https://github.com/FFmpeg/nv-codec-headers/releases/download/n13.0.19.1/nv-codec-headers-13.0.19.1.tar.gz|eab9d02d461035a4baded23d4f2e2834e5b17934820b79cea45baaf0c85383eb"
  # x264 has no release tarballs: the head of its `stable` branch.
  "x264-b35605ace3ddf7c1a5d67a2eb553f034aef41d55.tar.bz2|https://code.videolan.org/videolan/x264/-/archive/b35605ace3ddf7c1a5d67a2eb553f034aef41d55/x264-b35605ace3ddf7c1a5d67a2eb553f034aef41d55.tar.bz2|6eeb82934e69fd51e043bd8c5b0d152839638d1ce7aa4eea65a3fedcf83ff224"
  "x265_4.2.tar.gz|https://bitbucket.org/multicoreware/x265_git/downloads/x265_4.2.tar.gz|40b1ea0453e0309f0eba934e0ddf533f8f6295966679e8894e8f1c1c8d5e1210"
  "SVT-AV1-v4.3.0.tar.gz|https://gitlab.com/AOMediaCodec/SVT-AV1/-/archive/v4.3.0/SVT-AV1-v4.3.0.tar.gz|95ce8fc2381ba707e65ac8b9b2e165915bfbe9cd4d2f7b0f58d64ce31bd98f6d"
  "dav1d-1.5.5.tar.bz2|https://code.videolan.org/videolan/dav1d/-/archive/1.5.5/dav1d-1.5.5.tar.bz2|afc5378daba30eafd11d7b4f0ec863270d7b175f38393a2e1e0ff76f3a45c8b9"
  "vmaf-3.2.1.tar.gz|https://github.com/Netflix/vmaf/archive/refs/tags/v3.2.1.tar.gz|5df7386911bc15fd1ca783132528748d219768ae4fc5f8e0b61184f041648092"
  "ffmpeg-9.1.tar.xz|https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz|1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433"
  # Build-only tools (cmake and ninja are the repository's pinned ones, deps.lock).
  "cmake-4.5.1-linux-x86_64.tar.gz|https://github.com/Kitware/CMake/releases/download/v4.5.1/cmake-4.5.1-linux-x86_64.tar.gz|83b71181fb62b4fe8f26067a9321448572e7a43bd04ff6c7f54a24c33698f16d"
  "ninja-1.13.2-linux.zip|https://github.com/ninja-build/ninja/releases/download/v1.13.2/ninja-linux.zip|5749cbc4e668273514150a80e387a957f933c6ed3f5f11e03fb30955e2bbead6"
  "meson-1.12.1.tar.gz|https://github.com/mesonbuild/meson/releases/download/1.12.1/meson-1.12.1.tar.gz|ab0a6ca09f8ef70c564c8241fb5a23957886a0b53fb58412b5e07eaf07dba743"
)

SRC=$WORK/src; BLD=$WORK/build; DEPS=$WORK/deps; HOST=$WORK/host
rm -rf "$SRC" "$BLD" "$DEPS" "$HOST"
mkdir -p "$DL" "$SRC" "$BLD" "$DEPS" "$HOST/bin" "$PREFIX"

for s in "${SOURCES[@]}"; do
  IFS='|' read -r name url sha <<<"$s"
  if [ ! -f "$DL/$name" ]; then curl -fsSL --retry 3 -o "$DL/$name.part" "$url"; mv "$DL/$name.part" "$DL/$name"; fi
  echo "$sha  $DL/$name" | sha256sum -c --quiet -
done

unpack() { mkdir -p "$SRC/$2"; tar -xf "$DL/$1" -C "$SRC/$2" --strip-components=1; }
unpack cmake-4.5.1-linux-x86_64.tar.gz cmake
unpack meson-1.12.1.tar.gz meson
unzip -q -o "$DL/ninja-1.13.2-linux.zip" -d "$HOST/bin"
ln -sf "$SRC/cmake/bin/cmake" "$HOST/bin/cmake"
printf '#!/bin/sh\nexec python3 %s/meson/meson.py "$@"\n' "$SRC" >"$HOST/bin/meson"; chmod +x "$HOST/bin/meson"
export PATH="$HOST/bin:$PATH"
export PKG_CONFIG_PATH="$DEPS/lib/pkgconfig" PKG_CONFIG_LIBDIR="$DEPS/lib/pkgconfig:/usr/lib/x86_64-linux-gnu/pkgconfig:/usr/share/pkgconfig"
export CC=gcc CXX=g++
NINJA=(ninja -j "$JOBS" -l "$LOAD")
CMAKE_COMMON=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$DEPS" -DCMAKE_INSTALL_LIBDIR=lib
              -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DCMAKE_POLICY_VERSION_MINIMUM=3.5)
MESON_COMMON=(--prefix="$DEPS" --libdir=lib --buildtype=release --default-library=static)

# nv-codec-headers n13.0.19.1 (NVENC API 13.0: driver >= 570 on Linux)
unpack nv-codec-headers-13.0.19.1.tar.gz nv-codec-headers
make -C "$SRC/nv-codec-headers" PREFIX="$DEPS" install

# x264 (8- and 10-bit in one library)
unpack x264-b35605ace3ddf7c1a5d67a2eb553f034aef41d55.tar.bz2 x264
( cd "$SRC/x264" && ./configure --prefix="$DEPS" --enable-static --enable-pic --disable-cli --bit-depth=all \
    && make -j "$JOBS" -l "$LOAD" && make install )

# x265 4.2, multilib: the 10-bit build linked into the 8-bit one (libx265 picks by param at run time)
unpack x265_4.2.tar.gz x265
X265_COMMON=(-DENABLE_SHARED=OFF -DENABLE_CLI=OFF -DENABLE_LIBNUMA=OFF)
cmake -S "$SRC/x265/source" -B "$BLD/x265-10" "${CMAKE_COMMON[@]}" "${X265_COMMON[@]}" -DHIGH_BIT_DEPTH=ON -DEXPORT_C_API=OFF
"${NINJA[@]}" -C "$BLD/x265-10"
mkdir -p "$BLD/x265-8"; cp "$BLD/x265-10/libx265.a" "$BLD/x265-8/libx265_main10.a"
cmake -S "$SRC/x265/source" -B "$BLD/x265-8" "${CMAKE_COMMON[@]}" "${X265_COMMON[@]}" \
  -DEXTRA_LIB=x265_main10.a -DEXTRA_LINK_FLAGS=-L. -DLINKED_10BIT=ON
"${NINJA[@]}" -C "$BLD/x265-8"
( cd "$BLD/x265-8" && mv libx265.a libx265_main.a \
    && printf 'CREATE libx265.a\nADDLIB libx265_main.a\nADDLIB libx265_main10.a\nSAVE\nEND\n' | ar -M )
install -D -m644 "$BLD/x265-8/libx265.a" "$DEPS/lib/libx265.a"
install -D -m644 "$SRC/x265/source/x265.h" "$DEPS/include/x265.h"
install -D -m644 "$BLD/x265-8/x265_config.h" "$DEPS/include/x265_config.h"
install -D -m644 "$BLD/x265-8/x265.pc" "$DEPS/lib/pkgconfig/x265.pc"

# SVT-AV1 v4.3.0
unpack SVT-AV1-v4.3.0.tar.gz svtav1
cmake -S "$SRC/svtav1" -B "$BLD/svtav1" "${CMAKE_COMMON[@]}" -DBUILD_SHARED_LIBS=OFF -DBUILD_APPS=OFF -DBUILD_TESTING=OFF
"${NINJA[@]}" -C "$BLD/svtav1" install

# dav1d 1.5.5
unpack dav1d-1.5.5.tar.bz2 dav1d
meson setup "$BLD/dav1d" "$SRC/dav1d" "${MESON_COMMON[@]}" -Denable_tools=false -Denable_tests=false
"${NINJA[@]}" -C "$BLD/dav1d" install

# libvmaf 3.2.1 and its `vmaf` CLI (built-in models, float extractors too; no CUDA)
unpack vmaf-3.2.1.tar.gz vmaf
meson setup "$BLD/vmaf" "$SRC/vmaf/libvmaf" "${MESON_COMMON[@]}" -Denable_tests=false -Denable_docs=false \
  -Denable_tools=true -Dbuilt_in_models=true -Denable_float=true -Denable_cuda=false
"${NINJA[@]}" -C "$BLD/vmaf" install

# ffmpeg 9.1
unpack ffmpeg-9.1.tar.xz ffmpeg
FFMPEG_FLAGS=(--prefix="$PREFIX" --cc=gcc --cxx=g++ --pkg-config-flags=--static
  --extra-cflags="-I$DEPS/include" --extra-ldflags="-L$DEPS/lib" --extra-libs="-lstdc++ -lpthread -lm -ldl"
  --enable-gpl --enable-version3 --enable-static --disable-shared --disable-doc --disable-ffplay
  --disable-autodetect --enable-zlib
  --enable-libx264 --enable-libx265 --enable-libsvtav1 --enable-libdav1d --enable-libvmaf
  --enable-ffnvcodec --enable-cuda --enable-cuvid --enable-nvdec --enable-nvenc)
( cd "$SRC/ffmpeg" && ./configure "${FFMPEG_FLAGS[@]}" && make -j "$JOBS" -l "$LOAD" && make install )

# The prefix keeps only what the spike runs.
rm -rf "$PREFIX/include" "$PREFIX/lib" "$PREFIX/share/ffmpeg"
install -m755 "$DEPS/bin/vmaf" "$PREFIX/bin/vmaf"
mkdir -p "$PREFIX/share/vmaf/model"
for m in vmaf_v0.6.1 vmaf_v0.6.1neg vmaf_4k_v0.6.1 vmaf_4k_v0.6.1neg; do
  install -m644 "$SRC/vmaf/model/$m.json" "$PREFIX/share/vmaf/model/$m.json"
done
mkdir -p "$PREFIX/share/encodeceiling"
{
  echo "built $(date -u +%FT%TZ) on $(. /etc/os-release; echo "$PRETTY_NAME"), $(ldd --version | head -1), $(gcc --version | head -1)"
  for s in "${SOURCES[@]}"; do IFS='|' read -r name url sha <<<"$s"; echo "$name $sha"; done
  echo "ffmpeg configure: ${FFMPEG_FLAGS[*]}" | sed "s|$WORK|\$WORK|g; s|$PREFIX|\$PREFIX|g"
} >"$PREFIX/share/encodeceiling/BUILD-INFO"
echo "build_linux_tools.sh: done: $PREFIX"
