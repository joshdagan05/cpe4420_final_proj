#!/usr/bin/env bash
# Raspberry Pi OS-activity counters for the final persistent-pool implementation.
# perf runs outside the program; this script is the project location for counter collection.

set -euo pipefail

VIDEO="../../bbb_sunflower_2160p_60fps_normal.mp4"
MAX_FRAMES=80             # Zero processes until end-of-video; 80 keeps each perf repetition bounded.
METRICS_INTERVAL=80
THREAD_COUNTS=(1 2 3 4 8)
OUTPUT="results/final_persistent_pool_set_c.txt"

# Context switches and migrations are kernel events: with the Raspberry Pi OS default
# perf_event_paranoid=2, perf counts user space only and reports them as 0.
if (( $(cat /proc/sys/kernel/perf_event_paranoid) > 1 )); then
    echo "kernel.perf_event_paranoid is $(cat /proc/sys/kernel/perf_event_paranoid); run 'sudo sysctl kernel.perf_event_paranoid=1' first (set it back to 2 afterwards)." >&2
    exit 1
fi

mkdir -p results
: > "$OUTPUT"

for threads in "${THREAD_COUNTS[@]}"; do
    command=(./sobel_optimized
        --input "$VIDEO"
        --max-frames "$MAX_FRAMES"
        --metrics-interval "$METRICS_INTERVAL"
        --threads "$threads")

    # Warm the executable and decoder once without collecting counters.
    "${command[@]}" >/dev/null

    {
        printf '\n===== Set C: persistent-pool-%sT =====\n' "$threads"
        printf 'start_frame=0 max_frames=%s processed_frames_at_most=%s\n' \
            "$MAX_FRAMES" "$MAX_FRAMES"
        perf stat -r 5 \
            -e task-clock,context-switches,cpu-migrations,page-faults,cycles,instructions,cache-references,cache-misses -- \
            "${command[@]}"
    } >> "$OUTPUT" 2>&1
done

echo "Wrote raw persistent-pool OS-activity counters to $OUTPUT"
