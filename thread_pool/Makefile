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
VIDEO ?= ../../bbb_sunflower_2160p_60fps_normal.mp4
MAX_FRAMES ?= 10
METRICS_INTERVAL ?= 10

.PHONY: all clean correctness test help
all: $(ORIGINAL) $(OPTIMIZED)

$(ORIGINAL): src/scalar_driver.cpp $(COMMON_SOURCES) includes/memory_pipelines.hpp includes/video_driver.hpp
	$(CXX) $(COMMON_FLAGS) $(ORIGINAL_FLAGS) src/scalar_driver.cpp $(COMMON_SOURCES) -o $@ $(LDLIBS)

$(OPTIMIZED): src/optimized_driver.cpp $(COMMON_SOURCES) src/compare.cpp includes/memory_pipelines.hpp includes/video_driver.hpp includes/compare.hpp
	$(CXX) $(COMMON_FLAGS) $(OPTIMIZED_FLAGS) src/optimized_driver.cpp $(COMMON_SOURCES) src/compare.cpp -o $@ $(LDLIBS)

# Example: make correctness MAX_FRAMES=10
correctness: all
	@mkdir -p results
	./$(ORIGINAL) --input "$(VIDEO)" --max-frames $(MAX_FRAMES) --metrics-interval $(METRICS_INTERVAL) --output results/correctness_original_last_of_$(MAX_FRAMES).png
	@for threads in 1 2 4 8; do \
		./$(OPTIMIZED) --input "$(VIDEO)" --max-frames $(MAX_FRAMES) --metrics-interval $(METRICS_INTERVAL) --threads $$threads --output results/correctness_optimized_$${threads}t_last_of_$(MAX_FRAMES).png --reference results/correctness_original_last_of_$(MAX_FRAMES).png; \
	done

# Synthetic boundary/partition correctness tests (no video needed). Built with the optimized flags.
SYNTHETIC := tests/synthetic_test
$(SYNTHETIC): tests/synthetic_test.cpp $(COMMON_SOURCES) includes/memory_pipelines.hpp
	$(CXX) $(COMMON_FLAGS) $(OPTIMIZED_FLAGS) tests/synthetic_test.cpp $(COMMON_SOURCES) -o $@ $(LDLIBS)

test: $(SYNTHETIC)
	./$(SYNTHETIC)

clean:
	rm -f $(ORIGINAL) $(OPTIMIZED) $(SYNTHETIC)

help:
	@echo 'Build: make    Synthetic tests: make test'
	@echo 'Original: ./sobel_original --input <video> [--max-frames <n>] [--metrics-interval <n>] [--output image.png]'
	@echo 'Optimized: ./sobel_optimized --input <video> --threads <n> [--max-frames <n>] [--metrics-interval <n>] [--output image.png] [--reference original.png]'
