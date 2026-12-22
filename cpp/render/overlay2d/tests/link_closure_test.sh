#!/usr/bin/env bash
# The link-closure check's negative control: in a scratch configure of INTERFACE targets, a root whose closure reaches
# pld_rhi fails naming the path, and one whose closure does not passes.
set -euo pipefail
cmake="$1"
check="$2"
work="$(mktemp -d "${TMPDIR:-/tmp}/pld-overlay2d-closure.XXXXXX")"
trap 'rm -rf "$work"' EXIT
write() {  # $1: dir, $2: whether the middle target links pld_rhi
  mkdir -p "$1"
  cat > "$1/CMakeLists.txt" <<CML
cmake_minimum_required(VERSION 3.28)
project(closure NONE)
add_library(pld_rhi INTERFACE)
add_library(middle INTERFACE)
add_library(leaf INTERFACE)
target_link_libraries(middle INTERFACE leaf)
if($2)
  target_link_libraries(middle INTERFACE \$<\$<CONFIG:Release>:pld_rhi>)
endif()
add_library(root INTERFACE)
target_link_libraries(root INTERFACE middle)
set(PLD_OVERLAY2D_PRODUCTION root)
include("$check")
cmake_language(DEFER DIRECTORY "\${CMAKE_SOURCE_DIR}" CALL pld_overlay2d_link_closure)
CML
}
write "$work/bad" 1
write "$work/good" 0
if out="$("$cmake" -S "$work/bad" -B "$work/bad/b" 2>&1)"; then
  echo "FAIL: a root reaching pld_rhi configured"; exit 1
fi
tr -s " \n" "  " <<<"$out" | grep -q "root reaches pld_rhi: root -> middle -> pld_rhi" || { echo "FAIL: the path is not named:"; echo "$out"; exit 1; }
"$cmake" -S "$work/good" -B "$work/good/b" > /dev/null || { echo "FAIL: a clean root did not configure"; exit 1; }
echo "ok: the reaching root fails naming root -> middle -> pld_rhi; the clean root configures"
