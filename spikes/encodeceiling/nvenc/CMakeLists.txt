# nvceil — the encode-ceiling spike's NVENC harness. Standalone: configure this directory on its own.
#   cmake -S spikes/encodeceiling/nvenc -B spikes/encodeceiling/nvenc/build -G Ninja -DCMAKE_BUILD_TYPE=Release
# nv-codec-headers come from the dependency install (tools/env puts it on CMAKE_PREFIX_PATH); the binary links only
# libdl and libpthread (CUDA, NVENC and NVML are loaded at run time), with libstdc++ static so it runs on any glibc host
# at least as new as the build host's.
cmake_minimum_required(VERSION 3.20)
project(nvceil CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_path(FFNVCODEC_INCLUDE ffnvcodec/nvEncodeAPI.h REQUIRED)
add_executable(nvceil nvceil.cpp)
target_include_directories(nvceil SYSTEM PRIVATE "${FFNVCODEC_INCLUDE}")
# Production's colour tags (kVideoTags), header-only.
target_include_directories(nvceil PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../../cpp/media/include")
target_compile_options(nvceil PRIVATE -O2 -Wall -Wno-missing-field-initializers -ffp-contract=off -fno-fast-math)
target_link_libraries(nvceil PRIVATE dl pthread -static-libstdc++ -static-libgcc)
