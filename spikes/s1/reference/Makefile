CXX ?= clang++
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra -Wno-unused-variable -ffp-contract=off -fno-fast-math
LDLIBS = -lz
BIN = build/ref_render build/exact_render build/exact_coverage build/selftest
HDR = engine.hpp render_main.hpp ../common/pdl.h ../common/samples.h

all: $(BIN)
build/%: %.cpp $(HDR)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $< -o $@ $(LDLIBS)
test: all
	./build/selftest
clean:
	rm -rf build
.PHONY: all test clean
