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
│   ├── tests/     # synthetic boundary/partition correctness tests (make test)
│   ├── results/   # generated images, FPS CSV, and perf output
│   ├── Makefile
│   └── perf_count.sh
├── Makefile
└── README.md
```

The root `Makefile` forwards `make`, `make clean`, `make test`, and `make correctness` to `thread_pool/`.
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

| Check | Result |
|---|---|
| Synthetic boundary and partition tests (`make test`, [`thread_pool/tests/synthetic_test.cpp`](thread_pool/tests/synthetic_test.cpp)) | **3564 cases, 0 failures.** Compares the pool and the Lab 7 halo kernel against an independent textbook reference and the scalar path. Covers 18 sizes from 1x1 to 216x384, including rows or cols < 3 and more threads than rows; 6 patterns (random, black, white, saturating checkerboard, vertical and horizontal edges); 1-16 threads; pool reuse across different frames. A deliberately broken reference produced 1959 failures, so the test detects errors. |
| Frame 600 (4K), course FNV-1a | `2128962668736527017` for the reference, Lab 7 and the pool at 1/4/8 threads. 0 differing pixels. |
| 80 frames from frame 0, last frame | `8955581512195011755` in all 100 timed runs (Lab 7 and pool, 1-8 threads, 2400 and 2800 MHz) |
| 15,000 frames from frame 0, last frame | `11954037801250011405` (all four configurations) |
| Full video (38,072 frames), last frame | `10940092884356784933` |
| `make correctness MAX_FRAMES=10` | Reference = pool at 1/2/4/8 threads (frame 9: `12455677329438222041`) |

- **Checksum constant.** All checksums use the course FNV-1a offset basis `14695981039346656037`.
- **Historical Lab 7 values.** Lab 7's driver used a nonstandard basis, `1469598103934665603` (missing the final digit 7). Its frame-600 value `12357601980166039083` is historical and nonstandard.
- **Removed value.** The earlier value `650128286821915074` in this file was not reproduced by any run and has been removed.

## Final Raspberry Pi results

**Setup.**
- Raspberry Pi 5 16 GB, Active Cooler, firmware 2025-06-13, kernel 6.18, rpi-connect disabled.
- Clocks pinned (`performance` governor) and verified. 2800 MHz booted one-shot via `tryboot.txt` with automatic voltage.
- 75 °C guard; no run throttled.

**The four configurations:**

| # | Configuration | Software | Clock |
|---|---|---|---|
| 1 | Baseline | Lab 7 `sobel_threaded_halo_preallocated` (threads created and joined each frame) | 2400 MHz (stock) |
| 2 | Baseline overclocked | same | 2800 MHz |
| 3 | Thread pool | this repo: persistent pool + specialised stencil | 2400 MHz (stock) |
| 4 | Thread pool overclocked | same | 2800 MHz |

### Three measurement methods

| Method | What it is | Used for |
|---|---|---|
| **A. End-to-end video** | Decode from frame 0 + Sobel, 15,000 frames (4 min 10 s of video), 4 threads, one run per configuration. The pool was also run over the whole film. | Headline throughput and energy |
| **B. Short real-video, repeated** | 80 frames from frame 0, 5 interleaved runs, 1/2/3/4/8 threads | Run-to-run spread and thread scaling |
| **C. Frame 600, repeated** | One decoded frame processed 200 times after 10 warm-up iterations, 5 runs, kernel-only perf counters | Explaining the speedup; power. Best-case absolute speed, because no decoder competes for cores. |

### A. End-to-end video (headline)

| Configuration (4 threads) | FPS (decode + Sobel) | Speedup | Whole film | Sobel ms/frame | Decode ms/frame | Energy/frame |
|---|---:|---:|---:|---:|---:|---:|
| 1 Lab 7, stock | 16.42 | 1.00x | 38.6 min (proj.) | 35.42 | 25.48 | 276 mJ |
| 2 Lab 7, 2800 | 18.24 | 1.11x | 34.8 min (proj.) | 32.15 | 22.67 | 289 mJ |
| 3 Pool, stock | 20.74 | 1.26x | **31.1 min (measured, 20.43 FPS)** | 23.46 | 24.77 | **218 mJ** |
| 4 Pool, 2800 | **22.24** | **1.35x** | 28.5 min (proj.) | 21.48 | 23.49 | 233 mJ |

- **Energy** is the mean of the summed PMIC rails (`vcgencmd pmic_read_adc`) × run time ÷ frames. **It is not total board power.**
- **Peak temperature** was 63.9 °C across all four runs.

### B. Kernel ms/frame on real video, 5-run median

| Configuration | 1T | 2T | 3T | 4T | 8T |
|---|---:|---:|---:|---:|---:|
| Lab 7, stock | 96.71 | 48.56 | 32.80 | 29.68 | 28.91 |
| Lab 7, 2800 | 82.97 | 41.73 | 28.43 | 26.70 | 25.36 |
| Pool, stock | 54.87 | 27.61 | 20.23 | 20.53 | 18.07 |
| Pool, 2800 | 47.05 | 23.73 | 17.94 | 18.55 | **16.49** |

### C. Frame 600, 4 threads

| Configuration | ms/frame | FPS | Speedup | Energy/frame (rails) |
|---|---:|---:|---:|---:|
| Lab 7, stock | 26.65 | 37.5 | 1.00x | 136 mJ |
| Lab 7, 2800 | 23.16 | 43.2 | 1.15x | 150 mJ |
| Pool, stock | 15.07 | 66.3 | 1.77x | 90 mJ |
| Pool, 2800 | 13.59 | 73.6 | 1.96x | 99 mJ |

### Interpretation

- **The improvement comes from the persistent pool and the specialised stencil together.** They were added in one change, and a pool-only variant was not measured.
  - Kernel-only counters show 40 % fewer instructions per frame (0.565 G → 0.340 G) and 6 % higher IPC.
  - Together these account for the 1.76x single-thread speedup, where the pool cannot matter. So the stencil is the larger contributor.
  - The pool halves context switches (12.8 → 6.3 per frame at 4T) and keeps 8 threads from losing speed (−2 % vs −17 % for Lab 7).
- **Decoder contention limits 4-thread scaling on video (measured).** OpenCV's FFmpeg decoder runs 4 background threads that keep decoding while Sobel runs.
  - Capping the decoder at 1 thread cut 4T kernel time from 20.4 to 17.3 ms.
  - But decode slowed from 25.9 to 41.7 ms/frame, so the default stays faster end to end.
  - This is why 4 threads is no faster than 3 on video, and why 8 is fastest.
- **Memory bandwidth is a hypothesis only.** It is consistent with the slightly lower IPC at 2800 but was not measured directly.
- **Decode (about 25 ms/frame) is serial** and is now more than half of each frame's time. The next gain is in the decode stage, not the kernel.

### Fastest vs validated

| | Configuration | Result | Evidence |
|---|---|---|---|
| Fastest measured | Pool, 2800 MHz, **8 threads** | 60.7 kernel FPS, 24.2 FPS end to end | Short runs only (5 × 80 frames) |
| Fastest validated in sustained runs | Pool, 2800 MHz, **4 threads** | 22.24 FPS | 15,000-frame video (peak 63.3 °C); 20-minute frame-600 run (peak 71.6 °C, no throttling) |
| Most energy-efficient | Pool, stock, 4 threads | 218 mJ/frame | Method A |

### Limitations

- **Method A** is one run per configuration and covers the first 4 min 10 s of the video (whole film for the pool at stock only).
- **Pool and stencil** shares are inferred, not measured separately.
- **Power** is PMIC rails only.
- **8 threads at 2800** were not sustained-tested.
- **The earlier Lab 7 baseline of 41.55 ms/frame** previously quoted here was recorded while `rpi-connectd` was leaking memory and flooding the kernel log. It is invalid.

### Reproducing

```sh
make && make test                       # build, then run the synthetic correctness tests
make correctness MAX_FRAMES=10          # video correctness, reference vs pool at 1/2/4/8 threads
cd thread_pool
./sobel_optimized --input ../../bbb_sunflower_2160p_60fps_normal.mp4 --threads 4 --max-frames 15000   # Method A (pool)
```

- **Setup before timing:** disable rpi-connect (`rpi-connect off`) and pin the clock (`performance` governor). Record `vcgencmd measure_clock arm` and `vcgencmd get_throttled`.
- **Lab 7 comparison runs and Methods B and C** used the course-project benchmark harness (`stream_bench`, `hw_bench`, `s3_*.sh`). It is kept with the project report, not in this repository.

### Collecting OS counters

[`thread_pool/perf_count.sh`](thread_pool/perf_count.sh) runs `perf stat -r 5` per thread count and writes `results/final_persistent_pool_set_c.txt`.

- **Context switches and migrations are kernel events.** With the Raspberry Pi OS default `kernel.perf_event_paranoid=2`, perf counts user space only and reports them as 0. That is what the older copy of `results/final_persistent_pool_set_c.txt` shows.
- **The script now stops with a message if paranoid is above 1.** Run `sudo sysctl kernel.perf_event_paranoid=1` first and set it back to 2 afterwards.
- **Counts are whole-process,** so they include FFmpeg's decoder threads.

## Source-result provenance

- Lab 7 4K timing and counter data: `../lab7/results/set_a_cycles_instructions.txt` and
  `../lab7/results/set_c_os_activity.txt`.
- Lab 6 1080p scaling data: `../lab6/outputs/lab6_summary.md`.
- Lab 5 single-thread compiler results: `../lab5/outputs/lab5_summary.md`.
