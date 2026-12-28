#!/usr/bin/env bash
# devenv-inputs: deps.lock deps.d/*.lock deps.d/**/*.patch rust-toolchain.toml tools/bootstrap tools/lib/bootstrap.py tools/env
set -euo pipefail

case "$(uname -s)" in
  # Macs already have Xcode and Rust. Keep their usual Homebrew and lock setup.
  Darwin)
    if [[ -d /opt/homebrew/bin ]]; then export PATH="$PATH:/opt/homebrew/bin"; fi
    exec tools/bootstrap
    ;;
  Linux) ;;
  *) echo "Palladion needs macOS or Linux" >&2; exit 1 ;;
esac

# A machine Palladion has no build for is refused before anything is installed.
tools/env --platform >/dev/null

# Ubuntu's rustup puts the proxies on both bash and zsh's PATH without
# editing shell startup files. Respect an existing user install too.
export PATH="$PATH:$HOME/.cargo/bin"
packages=()
missing() { ! command -v "$1" >/dev/null; }
if missing rustup; then packages+=(rustup); fi
if missing cc || missing g++ || missing make; then packages+=(build-essential); fi
for tool in curl git zsh; do
  if missing "$tool"; then packages+=("$tool"); fi
done
# Film inspection outside tools/env; builds still use the lock's LGPL FFmpeg.
if missing ffmpeg || missing ffprobe; then packages+=(ffmpeg); fi
dpkg-query -W -f='${Status}' libvulkan1 2>/dev/null | grep -q ' ok installed' || packages+=(libvulkan1)
if ((${#packages[@]})); then
  sudo -n apt-get update -q
  sudo -n DEBIAN_FRONTEND=noninteractive NEEDRESTART_MODE=l apt-get install -yq --no-remove --no-install-recommends "${packages[@]}"
fi

channel=$(python3 -c 'import tomllib; print(tomllib.load(open("rust-toolchain.toml", "rb"))["toolchain"]["channel"])')
rustup toolchain install "$channel" --profile minimal --no-self-update \
  -c clippy -c rustfmt -t wasm32-wasip1 -t wasm32-unknown-unknown

# The lock supplies Python, CMake and the patched software Vulkan driver.
# Leave driver selection to the caller so hardware still wins where present.
exec tools/bootstrap --extra cpu-vulkan
