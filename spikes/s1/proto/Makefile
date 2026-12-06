CXX ?= clang++
CXXFLAGS ?= -std=c++20 -O3 -g -ffp-contract=off -fno-fast-math -Wall -Wno-unused-function
UNAME := $(shell uname -s)
ifeq ($(UNAME),Linux)
  CXXFLAGS += -march=x86-64-v3 -pthread
endif
SRC := src/strips.cpp src/resolve_cpu.cpp
build/s1cpu: src/s1cpu.cpp $(SRC) src/*.h ../common/*.h
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ src/s1cpu.cpp $(SRC) -lz
clean:
	rm -rf build
build/s1metal: src/metal_main.mm $(SRC) src/*.h ../common/*.h
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -fobjc-arc -o $@ src/metal_main.mm $(SRC) -lz -framework Metal -framework Foundation
