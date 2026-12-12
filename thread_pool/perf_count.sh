#!/usr/bin/env bash
# Raspberry Pi OS-activity counters for the final persistent-pool implementation.
# perf runs outside the program; this script is the project location for counter collection.

set -euo pipefail

VIDEO="../../bbb_sunflower_2160p_60fps_normal.mp4"
MAX_FRAMES=80             # Zero processes until end-of-video; 80 keeps each perf repetition bounded.
METRICS_INTERVAL=80
THREAD_COUNTS=(1 2 4)
OUTPUT="results/final_persistent_pool_set_c.txt"

mkdir -p results
: > "$OUTPUT"

for threads in "${THREAD_COUNTS[@]}"; do
    command=(./sobel_optimized
        --input "$VIDEO"
        --max-frames "$MAX_FRAMES"
        --metrics-interval "$METRICS_INTERVAL"
        --threads "$threads")

    # Warm the executable and preloaded-range path once without collecting counters.
    "${command[@]}" >/dev/null

    {
        printf '\n===== Set C: persistent-pool-%sT =====\n' "$threads"
        printf 'start_frame=0 max_frames=%s processed_frames_at_most=%s\n' \
            "$MAX_FRAMES" "$MAX_FRAMES"
        perf stat -r 5 \
            -e task-clock,context-switches,cpu-migrations,page-faults -- \
            "${command[@]}"
    } >> "$OUTPUT" 2>&1
done

echo "Wrote raw persistent-pool OS-activity counters to $OUTPUT"
