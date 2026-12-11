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
├── thread_pool/
│   ├── src/       # executable drivers and grayscale/Sobel implementation
│   ├── includes/  # shared headers
│   ├── results/   # generated images, FPS CSV, and perf output
│   ├── Makefile
│   └── perf_count.sh
├── Makefile
└── README.md
```

The root `Makefile` forwards `make`, `make clean`, and `make correctness` to `thread_pool/`.
To run either executable directly, first enter `thread_pool/`.

Process the first ten frames sequentially and compare the final output frame from the reference
against the candidate at 1, 2, 4, and 8 worker threads:

```sh
make correctness MAX_FRAMES=10
```

The executables now begin at frame zero and decode one frame at a time; no video-frame range is
preloaded.  By default they continue until end-of-video.  Press Ctrl-C to stop early while
preserving final metrics.  `--max-frames` is an optional bounded test run, and
`--metrics-interval` controls how often the live status file is rewritten:

```sh
cd thread_pool
./sobel_optimized \
  --input ../../bbb_sunflower_2160p_60fps_normal.mp4 \
  --threads 4 --metrics-interval 60
```

Use `--output output.png` for normal inspectable-image mode.  Use `--reference reference.png`
with an output run to request a pixel-by-pixel comparison.

While running, the optimized program rewrites `results/live_persistent_pool.txt`; the scalar
reference rewrites `results/live_original.txt`.  These files include current status, processed
frame count, decode time, kernel time, and both FPS measures.  At shutdown or end-of-video, a
final record is appended to `results/fps_results.csv` and printed:

- `kernel_fps` times grayscale + Sobel processing only.
- `decode_plus_kernel_fps` includes sequential frame decoding plus grayscale + Sobel processing.

Live-metrics file writes happen only at the configured interval and are excluded from both FPS
calculations.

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

The final-project counter implementation is
[`thread_pool/perf_count.sh`](thread_pool/perf_count.sh).  Run it on the target Raspberry Pi
after building this directory:

```sh
cd thread_pool
bash perf_count.sh
```

It warms each configuration, then uses `perf stat -r 5` with `task-clock`,
`context-switches`, `cpu-migrations`, and `page-faults`.  Its default workload begins at frame
zero and processes 80 sequential frames per perf repetition.  It writes complete raw results to
`results/final_persistent_pool_set_c.txt`.  Edit `MAX_FRAMES`, `METRICS_INTERVAL`, or the tested
thread counts at the top of that script as needed.  Divide the reported mean
`context-switches` count by the final `processed_frames` value printed by the executable for
context-switches/frame. A successful persistent-pool experiment should be compared against the
prior 4-thread values of 7,235 total context switches and 90.44 context switches/frame.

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
