#!/usr/bin/env bash
# devenv-inputs: deps.lock deps.d/*.lock rust-toolchain.toml
#
# A Linux host for editing, reading, tools/env and the quick Python tests: the pinned Rust and this lock's
# dependency install (tools/bootstrap). The engine is not built here: builds and suites go to the machine pool
# (`devcloud run`). On macOS nothing is installed: tools/bootstrap is run by hand there.
#
# tools/bootstrap alone takes 20 minutes on a machine of 4 cores, longer than a host's boot may last: FFmpeg and
# OpenColorIO compile for 13, and the Vulkan SDK's server is slow. So those packages come from a pool machine that has
# this lock's install, and tools/bootstrap finds them in place and downloads the rest. Without a pool it does it all, in
# the background.
set -euo pipefail

install="$(tools/env --install-dir)"
if [ "$(uname -s)" != Linux ]; then
  [ -d "$install" ] || echo "no dependency install for this lock: run tools/bootstrap when the machine is free"
  exit 0
fi

export PATH="$PATH:$HOME/.cargo/bin"
rust="$(sed -n 's/^channel = "\(.*\)"$/\1/p' rust-toolchain.toml)"
if ! command -v rustup >/dev/null; then
  curl --proto '=https' --retry 5 -sSf https://sh.rustup.rs | sh -s -- -y --profile minimal --default-toolchain none --no-modify-path
fi
rustup toolchain install "$rust" --profile minimal --component rustfmt,clippy --no-self-update

if [ -d "$install" ]; then echo "dependency install present: $install"; exit 0; fi

# Puts the compiled packages and the Vulkan SDK under pkgs/, from a pool machine; fails where it can't get them in 4 minutes.
# shellcheck disable=SC2016  # the job's own variables
job='for p in $(sed -n "s/.*\"dir\": \"\(.*\)\".*/\1/p" "$(tools/env --install-dir)/manifest.json"); do
  grep -qE "\"(kind\": \"(cmake|configure|make)|name\": \"vulkan-sdk)\"" "$p/recipe.json" && echo "${p#/}"
done >.packages; tar -cf - -C / -T .packages | zstd -q -T0 -o devenv-packages.tar.zst'
from_pool() (
  command -v devcloud >/dev/null && command -v patchelf >/dev/null || exit 1
  pkgs="$(dirname "$install")/pkgs"
  mkdir -p "$pkgs"
  tmp="$(mktemp -d "$pkgs/../.devenv.XXXXXX")" && tmp="$(cd "$tmp" && pwd -P)" || exit 1   # beside pkgs/: each mv is a rename
  trap 'rm -rf "$tmp"' EXIT
  id="$(devcloud run --detach --cores 1 --gb 1 --limit 5m --name palladion-devenv-packages --out devenv-packages.tar.zst \
    --only tools --only deps.lock --only deps.d --only rust-toolchain.toml -- "$job")" || exit 1
  timeout 240 devcloud logs -f "$id" || { devcloud cancel "$id"; exit 1; }
  devcloud get "$id:devenv-packages.tar.zst" --to "$tmp/" && mkdir "$tmp/x" && tar --zstd -xf "$tmp/devenv-packages.tar.zst" -C "$tmp/x" || exit 1
  src="$(find "$tmp/x" -name recipe.json -printf '%h\n' -quit)"
  [ -n "$src" ] || exit 1
  src="$(dirname "$src")"
  # They name their own directory in text files (pkg-config's) and in FFmpeg's run paths: here it is this machine's.
  p="${src#"$tmp/x"}"
  { grep -rlIF "$p/" "$src" || true; } | xargs -r sed -i "s|$p/|$pkgs/|g" || exit 1
  while IFS= read -r f; do
    rpath="$(patchelf --print-rpath "$f" 2>/dev/null)" || continue
    case "$rpath" in *"$p/"*) patchelf --set-rpath "${rpath//"$p/"/"$pkgs/"}" "$f" || exit 1 ;; esac
  done < <(find "$src" -type f \( -path '*/bin/*' -o -name '*.so*' \))
  for f in "$src"/*; do [ -e "$pkgs/${f##*/}" ] || mv "$f" "$pkgs/" || exit 1; done
)

command -v patchelf >/dev/null || { sudo apt-get update -qq && sudo apt-get install -y -qq patchelf; }
if from_pool; then
  tools/bootstrap
else
  echo "no packages from a pool: tools/bootstrap makes them in the background, about 20 minutes" \
    "(journalctl --user -fu palladion-bootstrap); until then tools/env runs without the install"
  systemctl --user is-active --quiet palladion-bootstrap ||
    systemd-run --user --collect --quiet --unit=palladion-bootstrap --nice=10 --setenv=PATH="$PATH" --working-directory="$PWD" tools/bootstrap
fi
