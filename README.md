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

Every timed run below was bit-exact against the Lab 7 reference:

- **80 sequential frames from frame 0.** Lab 7 (`sobel_threaded_halo_preallocated`) and `sobel_optimized` both produced last-frame checksum `8955581512195011755`. That held in all 100 runs: 1/2/3/4/8 threads, stock and 2800 MHz.
- **Frame 600, repeated.** Course-basis FNV-1a `2128962668736527017`. Zero differing pixels against Lab 7 at 1, 4 and 8 threads, and millions of differing pixels against frames 599 and 601, which confirms the alignment.
- **Full video (38,072 frames, 4 threads).** Final-frame checksum `10940092884356784933`.
- **`make correctness MAX_FRAMES=10`.** Reference and pool match at 1/2/4/8 threads; frame 9 checksum is `12455677329438222041`.

The earlier frame-600 checksum `650128286821915074` in this file could not be reproduced on the Pi and has been replaced.

Lab 7's own driver used FNV offset basis `1469598103934665603`, which is missing the final digit 7. This project uses the course value `14695981039346656037`.

Small synthetic boundary and partition tests should still be added before final submission, as the project directions require.

## Raspberry Pi results (re-established baseline)

Measured on 2026-12-11 on the project Pi: Pi 5 16 GB, Active Cooler, firmware 2025-06-13, kernel 6.18. **rpi-connect was disabled.**

The earlier Lab 7 4-thread baseline of 41.55 ms/frame was recorded while `rpi-connectd` was leaking memory and flooding the kernel log, so it is not used. Lab 7 was re-measured in the same harness as the pool.

Clocks were pinned with the `performance` governor and verified. 2800 MHz was booted one-shot via `tryboot.txt`. The temperature guard was set at 75 °C; no run throttled.

### Real video: this repository's method

- Frames are decoded sequentially from frame 0, 80 frames per run.
- Kernel (grayscale+Sobel) time is measured separately from decode.
- Five interleaved runs per point; values are the median, with the range in brackets.

| Configuration, 4 threads | Kernel ms/frame | Kernel FPS | Speedup | Decode+kernel FPS |
|---|---:|---:|---:|---:|
| Lab 7, stock 2400 MHz (baseline) | 29.68 (29.16–29.84) | 33.7 | 1.00x | 18.24 |
| Lab 7, 2800 MHz | 26.70 (25.77–27.10) | 37.5 | 1.11x | 19.79 |
| Persistent pool, stock 2400 MHz | 20.53 (19.48–20.71) | 48.7 | 1.45x | 21.14 |
| Persistent pool, 2800 MHz | 18.55 (18.12–19.19) | 53.9 | 1.60x | 23.19 |

Kernel FPS by thread count:

| Configuration | 1T | 2T | 3T | 4T | 8T |
|---|---:|---:|---:|---:|---:|
| Lab 7, stock | 10.3 | 20.6 | 30.5 | 33.7 | 34.6 |
| Lab 7, 2800 | 12.1 | 24.0 | 35.2 | 37.5 | 39.4 |
| Pool, stock | 18.2 | 36.2 | 49.4 | 48.7 | 55.3 |
| Pool, 2800 | 21.3 | 42.1 | 55.7 | 53.9 | **60.7** |

**Full video, single run** (`sobel_optimized`, 4 threads, stock):

| Metric | Value |
|---|---|
| Frames | 38,072 |
| Wall time | 31.1 min |
| Kernel | 23.56 ms/frame (42.45 FPS) |
| Decode | 25.38 ms/frame |
| Decode+kernel | 20.43 FPS |
| Temperature | peak 61.7 °C, no throttling |

### Repeated frame 600 (controlled, cache-warm)

Frame 600 is processed 200 times after 10 warm-up iterations, 5 runs each. No video decoder runs alongside it, so speeds at 3-4 threads are a best case (see below).

| Configuration, 4 threads | ms/frame | FPS | Speedup | Energy/frame (sum of PMIC rails) |
|---|---:|---:|---:|---:|
| Lab 7, stock | 26.65 | 37.5 | 1.00x | 136 mJ |
| Lab 7, 2800 | 23.16 | 43.2 | 1.15x | 150 mJ |
| Pool, stock | 15.07 | 66.3 | 1.77x | 90 mJ |
| Pool, 2800 | 13.59 | 73.6 | 1.96x | 99 mJ |

### Counters and interpretation

Kernel-region perf counters, stock, per frame:

| Counter | Lab 7 | Pool |
|---|---:|---:|
| Instructions | 0.565 G | 0.340 G (−40 %) |
| IPC at 1 thread | 2.35 | 2.48 |
| Context switches at 4 threads | 12.8 | 6.3 |

- **Most of the speedup comes from the specialised stencil.** The single-thread gain of 1.76x matches the instruction cut times the IPC gain.
- **The persistent pool's own gain shows mainly at 8 threads.** Lab 7 loses 17 % going from 4 to 8 threads; the pool does not.
- **On real video, decoding competes with Sobel for cores.** OpenCV starts 4 FFmpeg decoder threads, which keep decoding upcoming frames while Sobel runs. At 4 threads this costs the kernel about 3 ms/frame (20.4 vs 17.3 ms with the decoder capped at 1 thread). That is why the pool is no faster at 4 threads than at 3 on video, and why 8 threads is fastest. Capping the decoder is slower overall (decode rises to 42 ms/frame), so the default stays faster end to end.
- **Decode (about 25 ms/frame, serial) is now as large as the kernel.** The next gain would come from a different decode design, not a faster kernel.

### Collecting OS counters

[`thread_pool/perf_count.sh`](thread_pool/perf_count.sh) runs `perf stat -r 5` per thread count and writes `results/final_persistent_pool_set_c.txt`.

- **Context switches and migrations are kernel events.** With the Raspberry Pi OS default `kernel.perf_event_paranoid=2`, perf counts user space only, so they read **0**. That is what the earlier `results/final_persistent_pool_set_c.txt` shows.
- **The script now stops with a message if paranoid is above 1.** Run `sudo sysctl kernel.perf_event_paranoid=1` first, and set it back to 2 afterwards.
- **Counts are whole-process,** so they include FFmpeg's decoder threads. Measured this way at 4 threads, the pool shows about 12 context switches per frame. The kernel-only figure above is 6.3.

## Source-result provenance

- Lab 7 4K timing and counter data: `../lab7/results/set_a_cycles_instructions.txt` and
  `../lab7/results/set_c_os_activity.txt`.
- Lab 6 1080p scaling data: `../lab6/outputs/lab6_summary.md`.
- Lab 5 single-thread compiler results: `../lab5/outputs/lab5_summary.md`.
