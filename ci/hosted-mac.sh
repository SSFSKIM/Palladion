#!/usr/bin/env bash
# What GitHub's `xcode-27` image lacks for the role `mac-hosted` (ci/hosts.toml ci_setup), run by the
# hosted runner before tools/bootstrap. The hosted runner only: it edits the job's PATH.
#
# - A cmake that starts. The image's Homebrew cmake is built for a macOS newer than the image's
#   (actions/runner-images#15460), so Kitware's build of the lock's version comes ahead of it.
# - TeX: latex and dvisvgm with the packages the SDK's external equations use, for the tests that
#   PALLADION_REQUIRE_TEX=1 makes fail without them.
set -euo pipefail
: "${GITHUB_PATH:?only a GitHub-hosted runner runs this}"
dir="$HOME/.local/share/palladion-ci-setup"
mkdir -p "$dir"
sw_vers; xcodebuild -version; sysctl -n machdep.cpu.brand_string hw.ncpu hw.memsize; df -h "$HOME"

cmake_version=4.5.1
cmake_sha256=e1fb288543e4eb2a410e385ecebc64323bda51f0205782f2b094ccd5d572ca2d
if [ ! -x "$dir/cmake/CMake.app/Contents/bin/cmake" ]; then
  curl -fsSL --retry 5 -o "$RUNNER_TEMP/cmake.tar.gz" \
    "https://github.com/Kitware/CMake/releases/download/v$cmake_version/cmake-$cmake_version-macos-universal.tar.gz"
  echo "$cmake_sha256  $RUNNER_TEMP/cmake.tar.gz" | shasum -a 256 -c -
  rm -rf "$dir/cmake"; mkdir "$dir/cmake"
  tar -xzf "$RUNNER_TEMP/cmake.tar.gz" -C "$dir/cmake" --strip-components 1
fi
# in one directory with ninja, as Homebrew has them: a configure given only cmake's directory finds both
mkdir -p "$dir/bin"
for p in cmake ctest cpack; do ln -sf "$dir/cmake/CMake.app/Contents/bin/$p" "$dir/bin/$p"; done
ln -sf /opt/homebrew/bin/ninja "$dir/bin/ninja"
echo "$dir/bin" >> "$GITHUB_PATH"
"$dir/bin/cmake" --version

tex="$dir/texlive"
if [ ! -x "$tex/bin/universal-darwin/dvisvgm" ]; then
  rm -rf "$tex" "$RUNNER_TEMP/install-tl"; mkdir "$RUNNER_TEMP/install-tl"
  curl -fsSL --retry 5 https://mirror.ctan.org/systems/texlive/tlnet/install-tl-unx.tar.gz \
    | tar -xz -C "$RUNNER_TEMP/install-tl" --strip-components 1
  "$RUNNER_TEMP/install-tl/install-tl" --no-interaction --scheme=basic --no-doc-install --no-src-install \
    --texdir="$tex" > "$RUNNER_TEMP/install-tl.log" || { tail -40 "$RUNNER_TEMP/install-tl.log"; exit 1; }
  "$tex/bin/universal-darwin/tlmgr" install standalone preview xkeyval currfile filehook gincltex adjustbox \
    collectbox varwidth amsmath amsfonts dvisvgm
fi
echo "$tex/bin/universal-darwin" >> "$GITHUB_PATH"
"$tex/bin/universal-darwin/latex" --version | head -1
"$tex/bin/universal-darwin/dvisvgm" --version
