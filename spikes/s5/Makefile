# S5 spike build. `make` builds what the host supports: Metal harness on macOS, Vulkan harness on Linux.
# SLANG = root of the Slang release (bin/, include/, lib/). CXX defaults per platform.
UNAME := $(shell uname)
ifeq ($(UNAME),Linux)
  SLANG ?= $(HOME)/s5/tools/slang
  CXX := $(or $(shell command -v clang++-20),g++-14)
else
  SLANG ?= $(HOME)/.local/share/palladion-spikes/s5-tools/slang
endif
CXXFLAGS := -std=c++23 -O2 -g -ffp-contract=off -fno-fast-math -Wall -Wno-unused -Wno-missing-braces -Isrc -I$(SLANG)/include
LDSLANG := -L$(SLANG)/lib -lslang-compiler -Wl,-rpath,$(SLANG)/lib
CORE := src/exprir.cpp src/exprs.cpp src/emit.cpp src/check.cpp src/tape_cpu.cpp
HARN := $(CORE) src/harness.cpp src/slang_compile.cpp
SPIRV_SRC := $(if $(wildcard src/emit_spirv.cpp),src/emit_spirv.cpp,src/emit_spirv_stub.cpp)

ifeq ($(UNAME),Darwin)
all: out/tool_emit shaders out/s5_metal
else
all: out/tool_emit shaders out/s5_vk
endif

out/tool_emit: $(CORE) src/tool_emit.cpp $(SPIRV_SRC) src/*.hpp
	@mkdir -p out/shaders
	$(CXX) $(CXXFLAGS) -o $@ $(CORE) src/tool_emit.cpp $(SPIRV_SRC)

# Offline (AOT) interpreter builds and the emitted sources for validation.
shaders: out/tool_emit
	./out/tool_emit out/shaders > out/tool_emit.log
	$(SLANG)/bin/slangc out/shaders/interp.slang -entry s5_main -stage compute -target spirv -o out/shaders/interp.spv
	$(SLANG)/bin/slangc out/shaders/interp.slang -entry s5_main -stage compute -target metal -o out/shaders/interp.slang.metal
	$(SLANG)/bin/slangc out/shaders/interp.slang -entry s5_main -stage compute -target wgsl -o out/shaders/interp.slang.wgsl

out/s5_metal: $(HARN) src/backend_metal.mm $(SPIRV_SRC) src/*.hpp
	$(CXX) $(CXXFLAGS) -fobjc-arc -o $@ $(HARN) $(SPIRV_SRC) src/backend_metal.mm $(LDSLANG) -framework Metal -framework Foundation

out/s5_vk: $(HARN) src/backend_vk.cpp $(SPIRV_SRC) src/*.hpp
	$(CXX) $(CXXFLAGS) -o $@ $(HARN) $(SPIRV_SRC) src/backend_vk.cpp $(LDSLANG) -lvulkan

.PHONY: all shaders
