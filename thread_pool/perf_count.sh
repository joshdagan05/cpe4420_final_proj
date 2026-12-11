#!/usr/bin/env bash
# Raspberry Pi OS-activity counters for the final persistent-pool implementation.
# perf runs outside the program; this script is the project location for counter collection.

set -euo pipefail

VIDEO="../bbb_sunflower_2160p_60fps_normal.mp4"
START_FRAME=600
FRAME_COUNT=10
PASSES=8                 # 10 frames x 8 passes = 80 processed frames per perf repetition.
THREAD_COUNTS=(1 2 4)
OUTPUT="results/final_persistent_pool_set_c.txt"

mkdir -p results
: > "$OUTPUT"

for threads in "${THREAD_COUNTS[@]}"; do
    command=(./sobel_optimized
        --input "$VIDEO"
        --start-frame "$START_FRAME"
        --frame-count "$FRAME_COUNT"
        --passes "$PASSES"
        --threads "$threads")

    # Warm the executable and preloaded-range path once without collecting counters.
    "${command[@]}" >/dev/null

    {
        printf '\n===== Set C: persistent-pool-%sT =====\n' "$threads"
        printf 'range=%s-%s frame_count=%s passes=%s processed_frames=%s\n' \
            "$START_FRAME" "$((START_FRAME + FRAME_COUNT - 1))" "$FRAME_COUNT" "$PASSES" \
            "$((FRAME_COUNT * PASSES))"
        perf stat -r 5 \
            -e task-clock,context-switches,cpu-migrations,page-faults -- \
            "${command[@]}"
    } >> "$OUTPUT" 2>&1
done

echo "Wrote raw persistent-pool OS-activity counters to $OUTPUT"
