D=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/include | head -1)
nice clang++-20 -std=c++23 -O1 -g -fsanitize=address -isystem $D src/clear.cpp -o bin/asan -L$D/../lib/VulkanLoader/lib -Wl,-rpath,$D/../lib/VulkanLoader/lib -lvulkan || exit 1
export ASAN_OPTIONS=detect_leaks=0:protect_shadow_gap=0
$CARD bin/asan stage/tumbler 960x540 out/tumbler form:asan,2-9,exact=exact,lean=2,again=1 form:asan,2-9,exact=exact,lean=2,again=1,faces=12 form:asan,2-9,exact=exact,lean=2,again=1,contrast=8 2>&1 | grep -v shapes | head -60
rm -rf out/tumbler/asan bin/asan
