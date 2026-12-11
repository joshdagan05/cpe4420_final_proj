# Raspberry Pi Grayscale + Sobel Final Project

This directory contains a correct scalar reference and a final-project candidate for the
4K, 60 fps Big Buck Bunny input.  The candidate combines a persistent worker pool with an
exact specialized Sobel stencil.  It is intended to be measured on the same Raspberry Pi used
for the final project.

## Implementations

`sobel_original` is the scalar reference.  It uses a full-frame grayscale image, the original
3x3 Sobel coefficient loops, exact Euclidean magnitude, and a zero-valued outer border.

`sobel_optimized` is the persistent-pool candidate:

- Worker threads are created once before the benchmark loop and joined only at shutdown.
- Each worker owns a fixed horizontal Sobel-output band and one preallocated private grayscale
  halo buffer.  Its halo contains the neighboring grayscale rows needed by its band, so workers
  do not need a processing-time dependency on each other.
- Each job signals the existing workers, waits for all bands to finish, and reuses the workers
  for the next iteration.
- The Sobel inner loop uses the exact algebraic form of the fixed kernels rather than generic
  coefficient loops:

  ```text
  Gx = (TR - TL) + 2(MR - ML) + (BR - BL)
  Gy = (TL + 2TM + TR) - (BL + 2BM + BR)
  ```

  This removes coefficient loads, zero multiplies, and the nested 3x3 loops without changing
  the Sobel result.

Both versions use the same grayscale arithmetic, exact magnitude calculation, and border
policy.  The optimized build uses `-ffp-contract=off` so that GCC does not fuse the BT.709
multiply/add operations and change grayscale truncation at a few pixel values.  They print the
required 64-bit FNV-1a checksum after the timed loop.

## Build and run

Run from this directory:

```sh
make
```

Project layout:

```text
cpe4420_final_proj/
├── src/       # executable drivers and grayscale/Sobel implementation
├── includes/  # shared headers
├── results/   # generated images, FPS CSV, and perf output
├── Makefile
└── perf_count.sh
```

Create a reference image from a three-frame range and compare the candidate at 1, 2, 4, and 8
worker threads.  The output image and checksum describe the final frame in the range:

```sh
  make correctness START_FRAME=600 FRAME_COUNT=10 PASSES=1
```

Benchmark one configuration.  `--frame-count` selects a contiguous range beginning at
`--start-frame`; `--passes` repeats the entire range in order.  Loading, decoding,
worker-pool construction, image output, and checksum calculation are outside the repeated loop:

```sh
./sobel_optimized \
  --input ../bbb_sunflower_2160p_60fps_normal.mp4 \
  --start-frame 600 --frame-count 10 --passes 8 --threads 4
```

Use `--output output.png` for normal inspectable-image mode.  Use `--reference reference.png`
with an output run to request a pixel-by-pixel comparison.

After every successful reference or optimized run, the program appends metrics to
`results/fps_results.csv` and prints two FPS values:

- `kernel_fps` times only grayscale + Sobel processing, excluding decoding, preloading, pool
  construction, output, and checksum work.  Use this for fair kernel-optimization comparisons.
- `decode_plus_kernel_fps` includes the requested frame range's video decode/preload time plus
  grayscale + Sobel processing.  It excludes output and checksum work.  For a playback-like
  result, use `--start-frame 0 --passes 1`; seeking to a later start frame can include decoder
  seek/startup work.  Additional passes reuse the preloaded frames and therefore amortize
  decoding across passes.

## Correctness status

The candidate was checked at 3840x2160 on Big Buck Bunny frame 600.  The reference and
persistent-pool variants at 1, 2, 4, and 8 threads all produced checksum
`650128286821915074`; each pixel comparison reported zero differing pixels and a maximum
absolute difference of zero.  This test verifies that both the halo partitioning and the
specialized stencil preserve the reference output for that frame.

Small synthetic boundary and partition tests should also be added before final submission, as
required by the project directions.

## Prior Raspberry Pi results and comparison baseline

The new persistent-pool/stencil code has passed correctness testing but has **not yet received
its required five-run Raspberry Pi timing experiment**.  The table below is therefore a
comparison baseline, not a claim that the new candidate has achieved these times.

The closest directly comparable prior result is Lab 7: the same 3840x2160 Big Buck Bunny
workload, 80 repeated kernel iterations, `-O3 -pthread` for the optimized executable, and
`perf stat -r 5`.  Its optimized code created and joined its worker threads on every iteration;
it did not contain the persistent pool or specialized stencil in this directory.

| Prior Lab 7 configuration | Mean elapsed time for 80 iterations | Time/frame | Throughput | Speedup vs. Lab 7 scalar reference |
|---|---:|---:|---:|---:|
| Scalar reference, 1 thread | 96.1564 s | 1201.96 ms | 0.83 FPS | 1.00x |
| Threaded halo, 1 thread | 8.12226 s | 101.53 ms | 9.85 FPS | 11.84x |
| Threaded halo, 2 threads | 4.39314 s | 54.91 ms | 18.21 FPS | 21.89x |
| Threaded halo, 4 threads | 3.3240 s | 41.55 ms | 24.07 FPS | 28.93x |
| Threaded halo, 8 threads | 3.293 s | 41.16 ms | 24.29 FPS | 29.20x |

The prior 8-thread result is the fastest measured Lab 7 result at 4K, but its run-to-run
variation was relatively high (±4.33% in that counter set).  On a four-core Pi, 4 threads are
the better default comparison point; the former 4-thread run was 41.55 ms/frame with much
lower variation (±0.53%).

For context only, the fastest result anywhere in the lab directories was Lab 6's 8-thread
result: 11.504 ms/frame (86.93 FPS) at **1920x1080**.  It cannot be compared numerically to the
4K final-project workload because it processes one quarter as many pixels.

## Expected effect and measurement plan

The persistent pool should reduce the overhead visible in the older per-iteration thread model:
Lab 7's Set C used `perf stat -r 5` over 80 4K kernel iterations.  The reported context-switch
counts are summarized below.  They are prior measurements of the thread-create/join version,
not measurements of this persistent-pool implementation.

| Prior Lab 7 threaded-halo configuration | Context switches / 80 frames | Context switches / frame | Context switches / second |
|---|---:|---:|---:|
| 1 thread | 933 | 11.66 | 113.076 |
| 2 threads | 2,172 | 27.15 | 262.457 |
| 4 threads | 7,235 | 90.44 | 868.383 |
| 8 threads | 7,799 | 97.49 | 926.424 |

At four threads, the former implementation incurred about 90 context switches per processed
frame while creating and joining workers for each iteration.  The persistent pool instead
keeps those workers alive, so its expected benefit is fewer scheduling transitions and less
thread-lifecycle overhead.  The specialized stencil should lower instruction count in the
Sobel stage by eliminating general-kernel work.  Neither expectation is evidence; confirm both
with measurements.

### Final persistent-pool measurement status

No final-project context-switch value is recorded yet.  An attempted `perf stat` collection in
the development workspace could not run because it is a WSL kernel without its matching
`linux-tools` package; it is not a valid Raspberry Pi measurement environment.  Do not compare
that failed attempt with the Raspberry Pi values above.

The final-project counter implementation is [`perf_count.sh`](perf_count.sh).  Run it on the
target Raspberry Pi after building this directory:

```sh
bash perf_count.sh
```

It warms each configuration, then uses `perf stat -r 5` with `task-clock`,
`context-switches`, `cpu-migrations`, and `page-faults`.  Its default workload is frames
600–609 repeated for eight passes (80 processed frames per perf repetition), and it writes the
complete raw results to `results/final_persistent_pool_set_c.txt`.  Edit the variables at the
top of that script to change the range, pass count, or tested thread counts.  Divide the
reported mean `context-switches` count by `frame_count × passes` for context-switches/frame. A
successful persistent-pool experiment should be compared against the prior 4-thread values of
7,235 total context switches and 90.44 context switches/frame.

For each thread count (at least 1, 2, and 4), collect five runs using the same frame and
iteration count as the comparison version.  Report median and range for milliseconds/frame,
FPS, and speedup.  Collect supported `perf stat` counters, at minimum cycles, instructions,
task-clock, and cache references or misses.  Warm up first, run each command for at least two
seconds, and record temperature/throttling state.  Compare the new 4-thread result first with
the Lab 7 4-thread baseline of 41.55 ms/frame and 90.44 context switches/frame, then recommend
the thread count supported by the new data.

## Source-result provenance

- Lab 7 4K timing and counter data: `../lab7/results/set_a_cycles_instructions.txt` and
  `../lab7/results/set_c_os_activity.txt`.
- Lab 6 1080p scaling data: `../lab6/outputs/lab6_summary.md`.
- Lab 5 single-thread compiler results: `../lab5/outputs/lab5_summary.md`.
