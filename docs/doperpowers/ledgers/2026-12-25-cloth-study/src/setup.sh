# on a machine with the card: compiles the host and makes the place
set -e; cd "$(dirname "$0")"; D=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/*/ | grep -v -e pkgs -e cache -e tools | while read d; do [ -x "$d/bin/slangc" ] && echo "$d"; done | tail -1); . "$D/env.sh" >/dev/null 2>&1 || true
[ -d ~/p3/venv ] || { python3 -m venv ~/p3/venv; ~/p3/venv/bin/pip -q install numpy scipy pillow slangpy==0.43.1; }
INC=$(find ~/sdk ~/.local/share/palladion-deps -path '*include/vulkan/vulkan.h' 2>/dev/null | head -1); LIB=$(find ~/sdk ~/.local/share/palladion-deps -name libvulkan.so 2>/dev/null | head -1)
g++ -O2 -std=c++17 -shared -fPIC vk.cpp -I"$(dirname "$(dirname "$INC")")" -o vk.so "$LIB" -Wl,-rpath,"$(dirname "$LIB")"
printf 'export SLANGC=%s/bin/slangc FFMPEG=%s/bin/ffmpeg\nexport PATH=~/p3/venv/bin:$PATH\n' "$D" "$D" > ~/p3/env.sh; cat ~/p3/env.sh
