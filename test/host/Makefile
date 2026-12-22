# Host build: runs the night light's logic and drawing on a computer.
#   make test     run all tests
#   make frames   render every screen and a simulated night to PNGs in out/
CXX ?= c++
CORE_DIR := ../../lib/oktowake_core/src
CXXFLAGS ?= -std=c++17 -O2 -g -Wall -Wextra -Wno-unused-parameter
CXXFLAGS += -I$(CORE_DIR) -I.
CORE_SRC := $(wildcard $(CORE_DIR)/*.cpp)
HDRS := $(wildcard $(CORE_DIR)/*.h) $(wildcard *.h)

build/tests: tests.cpp $(CORE_SRC) $(HDRS)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) tests.cpp $(CORE_SRC) -o $@

build/render_frames: render_frames.cpp $(CORE_SRC) $(HDRS)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) render_frames.cpp $(CORE_SRC) -o $@

test: build/tests
	./build/tests

frames: build/render_frames
	./build/render_frames out

clean:
	rm -rf build out

.PHONY: test frames clean
