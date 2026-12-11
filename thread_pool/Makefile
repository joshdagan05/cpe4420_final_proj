SHELL := /bin/bash
.SHELLFLAGS := -o pipefail -c

CXX := g++
COMMON_FLAGS := -std=c++17 -Wall -Wextra -Iincludes $(shell pkg-config --cflags opencv4)
ORIGINAL_FLAGS := -O0
# Keep BT.709 grayscale rounding bit-identical to the -O0 reference.  Without this, GCC may
# contract multiply/add expressions into FMA at -O3, changing a few grayscale truncations.
OPTIMIZED_FLAGS := -O3 -ffp-contract=off -pthread
LDLIBS := $(shell pkg-config --libs opencv4) -lm
ORIGINAL := sobel_original
OPTIMIZED := sobel_optimized
COMMON_SOURCES := src/memory_pipelines.cpp
VIDEO ?= ../bbb_sunflower_2160p_60fps_normal.mp4
START_FRAME ?= 600
FRAME_COUNT ?= 1
PASSES ?= 1

.PHONY: all clean correctness help
all: $(ORIGINAL) $(OPTIMIZED)

$(ORIGINAL): src/scalar_driver.cpp $(COMMON_SOURCES) includes/memory_pipelines.hpp includes/video_driver.hpp
	$(CXX) $(COMMON_FLAGS) $(ORIGINAL_FLAGS) src/scalar_driver.cpp $(COMMON_SOURCES) -o $@ $(LDLIBS)

$(OPTIMIZED): src/optimized_driver.cpp $(COMMON_SOURCES) src/compare.cpp includes/memory_pipelines.hpp includes/video_driver.hpp includes/compare.hpp
	$(CXX) $(COMMON_FLAGS) $(OPTIMIZED_FLAGS) src/optimized_driver.cpp $(COMMON_SOURCES) src/compare.cpp -o $@ $(LDLIBS)

# Example: make correctness START_FRAME=600 FRAME_COUNT=3 PASSES=1
correctness: all
	@mkdir -p results
	./$(ORIGINAL) --input "$(VIDEO)" --start-frame $(START_FRAME) --frame-count $(FRAME_COUNT) --passes $(PASSES) --output results/correctness_original_start_$(START_FRAME)_count_$(FRAME_COUNT).png
	@for threads in 1 2 4 8; do \
		./$(OPTIMIZED) --input "$(VIDEO)" --start-frame $(START_FRAME) --frame-count $(FRAME_COUNT) --passes $(PASSES) --threads $$threads --output results/correctness_optimized_$${threads}t_start_$(START_FRAME)_count_$(FRAME_COUNT).png --reference results/correctness_original_start_$(START_FRAME)_count_$(FRAME_COUNT).png; \
	done

clean:
	rm -f $(ORIGINAL) $(OPTIMIZED)

help:
	@echo 'Build: make'
	@echo 'Original: ./sobel_original --input <video> --start-frame <n> --frame-count <n> --passes <n> [--output image.png]'
	@echo 'Optimized: ./sobel_optimized --input <video> --threads <n> --start-frame <n> --frame-count <n> --passes <n> [--output image.png] [--reference original.png]'
