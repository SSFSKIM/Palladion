# chain.sh VERSION NEW: C12-film-light's view VERSION with my own matrices of what is mirrored (exact.slang's csShift; CHAIN: how many mirrors on; LOBE: rays of the lobe), as views/NEW. On l40s.
[ -e ~/.local/share/palladion/nvidia/env.sh ] && . ~/.local/share/palladion/nvidia/env.sh
cd ~/3d-lens; D=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/include | head -1); export SLANGC=$(ls ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/bin/slangc | head -1) SHADERS=$HOME/3d-lens/src
B=bin/pld-lens-$(cat src/*.cpp src/*.h | md5sum | cut -c1-10); mkdir -p bin views/$2; [ -x $B ] || clang++-20 -std=c++20 -O2 -isystem $D src/lens.cpp -o $B -L$D/../lib/VulkanLoader/lib -Wl,-rpath,$D/../lib/VulkanLoader/lib -lvulkan || exit 1
for f in ${FRAMES:-96 97 98 99 100 101 102 103}; do
  [ -e worlds/full.$f ] || ~/cin3d/venv/bin/python src/world.py stage ~/film-light/stage/clock $f worlds/full.$f
  for k in near far discs mirror places; do ln -sf ~/film-light/out/one/$1/$f.view.$k.f32 views/$2/; done; rm -f views/$2/$f.view.{shift,own,under}.f32
  WINDOW=960,540,-64,-64 $B worlds/full.$f 1088 668 views/$2/$f view:1 2>&1 | grep -v '"done"'
  python3 - $1 $2 $f <<'P'
import array, os, sys                                              # whose the surfaces are stays as it was: only the matrix and 1 / t are mine
a, b, f = sys.argv[1:]; one, two = os.path.expanduser(f"~/film-light/out/one/{a}/{f}.view."), os.path.expanduser(f"~/3d-lens/views/{b}/{f}.view.")
x, y = array.array("f", open(one + "under.f32", "rb").read()), array.array("f", open(two + "under.f32", "rb").read()); x[1::4] = y[1::4]; open(two + "under.f32", "wb").write(x.tobytes()); os.remove(two + "own.f32"); os.symlink(one + "own.f32", two + "own.f32")
P
done
