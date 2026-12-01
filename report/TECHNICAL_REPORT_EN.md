# Technical Note: UTF-8 Validation Benchmark with a 4-Point Stencil, AVX2 and a 3-Byte Halo

> This is the English version for reference. The [Japanese version](TECHNICAL_REPORT.md) is authoritative; if the two differ, the Japanese version prevails.

- **Date:** 1 December 2026 (reflects the re-benchmark of the fixed version)
- **Compared:** 8-state DFA (Base DFA) / scalar form of the same stencil (Scalar Geom) / Orson Peters' shift-DFA ([orlp.net](https://orlp.net/blog/utf8-dfa/), 2 lanes) / AVX2 stencil (1-Core, and Auto, which runs OpenMP in parallel above 64 KiB)

---

## 0. Revision notes (please read first)

1. **Correctness defect and fix.** The earlier revision wrongly accepted input in which a forbidden lead byte (`C0`, `C1`, `F5`–`FF`) was the last byte of a 32-byte block and fewer than 32 bytes followed (for example, `A` ×31 + `C0 AF`). All 12 test cases of that time passed and did not detect it. The current [`include/utf8_geom_avx2.h`](../include/utf8_geom_avx2.h) is fixed so that the scalar tail also checks the preceding byte, and a regression test and a differential test ([`tests/fuzz_diff_test.c`](../tests/fuzz_diff_test.c)) have been added.
2. **The figures in this note were measured on the fixed version.** The measurement method differs from that of the earlier records, so the effect of the fix cannot be derived from the difference between old and new figures.
3. **Attribution.** The vector technique (three nibble-table lookups and a continuation-byte check by saturating subtraction) belongs to the lineage of Keiser & Lemire (2020) ([NOTICE](../NOTICE)).
4. **The orlp code is not included.** No license statement could be found on that page. The "orlp" column was measured with code for the method on that page, placed locally (`local_only/`, not tracked by Git). To reproduce it, see the top of [`bench/utf8_geom_bench.c`](../bench/utf8_geom_bench.c).

---

## 1. Approach

UTF-8 validity is evaluated as a local condition on four points, $x_i = (b_{i-3}, b_{i-2}, b_{i-1}, b_i)$.

1. **AVX2 (32 bytes in parallel):** `_mm256_permute2x128_si256` and `_mm256_alignr_epi8` form the preceding 1–3 bytes; the need for continuation bytes, and the forbidden-byte and range conditions from three nibble tables (`_mm256_shuffle_epi8`), are decided without branches.
2. **64 KiB chunks + 3-byte halo:** each chunk depends only on the preceding 3 bytes, so the results can be combined in parallel with `reduction(|)`.
3. **Automatic selection by size:** inputs of 64 KiB or less run on one core and do not start OpenMP. The selection depends on the input size only; there is no run-time CPU detection (CPUID). AVX2 is required both at compile time and at run time.

## 2. Environment and method (Google Cloud Compute Engine Spot VMs)

| Item | `c4-standard-16` (C4) | `c4d-standard-16` (C4D) |
| :--- | :--- | :--- |
| CPU | Intel Xeon Platinum 8581C (8 cores / 16 threads) | AMD EPYC 9B45 (8 cores / 16 threads) |
| Cache (lscpu, as shown to the guest) | L1d 384 KiB / L2 16 MiB / L3 260 MiB | L1d 384 KiB / L2 8 MiB / L3 32 MiB |
| OS / compiler | Debian 12 / gcc 12.2.0 (`-O3 -march=native -fopenmp`) | same |
| Run-time settings | `OMP_PROC_BIND=true OMP_PLACES=cores`, `OPENMP_MAX_THREADS: 16` | same |

- Each value is the median of 7 trials of at least 50 ms. The unit is GB/s (1e9 bytes per second).
- The same buffer is read repeatedly. The values are for a warm cache and include no real I/O.
- Calls go through a `volatile` function pointer (not confirmed by disassembly).
- There are two inputs: mixed is a repeated fixed 46-byte pattern (mostly 3-byte characters), and ascii is `A` repeated.
- Each machine type was run once; run-to-run variation was not evaluated. At 64 KiB or less, Auto takes the same path as 1-Core, yet the values differ by up to about 3%. Treat differences of a few percent as measurement noise.
- On both VMs, the 12/12 tests, the boundary regression test and the differential test of 430,660 cases (0 mismatches) passed before measurement.

## 3. Results (fixed version, GB/s)

![Throughput Comparison](throughput_comparison.png)

### 3.1 mixed

| Size | Machine | Base DFA | Scalar Geom | orlp | AVX2 1-Core | AVX2 Auto | 1-Core / orlp | Auto / 1-Core |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 KB | C4 | 0.90 | 0.34 | 4.43 | 17.37 | 17.28 | 3.92x | 0.99x |
| 4 KB | C4D | 0.92 | 0.42 | 5.17 | 19.96 | 20.61 | 3.86x | 1.03x |
| 64 KB | C4 | 0.93 | 0.34 | 4.51 | 17.47 | 17.53 | 3.87x | 1.00x |
| 64 KB | C4D | 0.95 | 0.42 | 5.47 | 20.09 | 20.72 | 3.67x | 1.03x |
| 64KB+1 | C4 | 0.93 | 0.34 | 4.51 | 17.45 | 11.37 | 3.87x | 0.65x |
| 64KB+1 | C4D | 0.93 | 0.42 | 5.24 | 19.98 | 15.86 | 3.81x | 0.79x |
| 96 KB | C4 | 0.92 | 0.34 | 4.51 | 17.48 | 12.91 | 3.88x | 0.74x |
| 96 KB | C4D | 0.90 | 0.42 | 4.96 | 19.61 | 16.76 | 3.95x | 0.85x |
| 128 KB | C4 | 0.93 | 0.34 | 4.52 | 17.91 | 14.36 | 3.96x | 0.80x |
| 128 KB | C4D | 0.93 | 0.41 | 5.24 | 19.57 | 17.06 | 3.73x | 0.87x |
| 256 KB | C4 | 0.94 | 0.34 | 4.30 | 17.33 | 25.63 | 4.03x | 1.48x |
| 256 KB | C4D | 0.90 | 0.41 | 5.21 | 19.39 | 34.21 | 3.72x | 1.76x |
| 16 MB | C4 | 0.92 | 0.34 | 4.47 | 15.55 | 126.05 | 3.48x | 8.11x |
| 16 MB | C4D | 0.94 | 0.41 | 5.30 | 19.80 | 149.92 | 3.74x | 7.57x |
| 128 MB | C4 | 0.92 | 0.34 | 4.24 | 13.67 | 93.42 | 3.22x | 6.83x |
| 128 MB | C4D | 0.92 | 0.42 | 5.35 | 19.58 | 66.13 | 3.66x | 3.38x |

### 3.2 ASCII

| Size | Machine | Base DFA | Scalar Geom | orlp | AVX2 1-Core | AVX2 Auto | 1-Core / orlp | Auto / 1-Core |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 KB | C4 | 2.03 | 0.34 | 4.46 | 17.41 | 17.31 | 3.90x | 0.99x |
| 4 KB | C4D | 1.96 | 0.42 | 4.94 | 19.88 | 20.43 | 4.02x | 1.03x |
| 64 KB | C4 | 2.05 | 0.34 | 4.51 | 17.47 | 17.52 | 3.87x | 1.00x |
| 64 KB | C4D | 1.97 | 0.42 | 5.19 | 19.85 | 20.53 | 3.82x | 1.03x |
| 64KB+1 | C4 | 2.05 | 0.34 | 4.51 | 17.45 | 11.33 | 3.87x | 0.65x |
| 64KB+1 | C4D | 1.97 | 0.42 | 5.20 | 19.96 | 15.88 | 3.84x | 0.80x |
| 96 KB | C4 | 2.05 | 0.34 | 4.50 | 17.49 | 12.95 | 3.89x | 0.74x |
| 96 KB | C4D | 1.96 | 0.42 | 5.26 | 19.77 | 16.86 | 3.76x | 0.85x |
| 128 KB | C4 | 2.05 | 0.34 | 4.41 | 17.49 | 13.90 | 3.97x | 0.79x |
| 128 KB | C4D | 1.98 | 0.42 | 5.24 | 19.89 | 17.84 | 3.80x | 0.90x |
| 256 KB | C4 | 2.05 | 0.34 | 4.51 | 17.35 | 26.01 | 3.85x | 1.50x |
| 256 KB | C4D | 1.98 | 0.42 | 5.20 | 19.93 | 35.58 | 3.83x | 1.79x |
| 16 MB | C4 | 2.04 | 0.34 | 4.41 | 15.60 | 128.25 | 3.54x | 8.22x |
| 16 MB | C4D | 2.00 | 0.42 | 5.32 | 20.06 | 153.15 | 3.77x | 7.63x |
| 128 MB | C4 | 2.04 | 0.34 | 4.14 | 13.77 | 91.37 | 3.33x | 6.64x |
| 128 MB | C4D | 2.02 | 0.43 | 5.27 | 19.94 | 65.75 | 3.78x | 3.30x |

Data: [`data/benchmark_summary_auto.csv`](../data/benchmark_summary_auto.csv). Raw logs: [`data/gcp_rebench_20261201_140834/`](../data/gcp_rebench_20261201_140834/).

## 4. How to read the results

1. **Ratios for Auto above 64 KiB compare 16 threads with single-core code such as the scalar DFA.** For example, at 16 MB mixed, Auto is 137 times (C4) and 159 times (C4D) the Base DFA, but this includes the effect of parallelization and does not show algorithmic superiority. 16 is the number of threads available; at most as many threads as there are chunks (⌈size / 64 KiB⌉) do work: 2 at 128 KiB and 4 at 256 KiB.
2. **Single-core comparison:** AVX2 1-Core reached 13.67–17.91 GB/s on C4 and 19.39–20.09 GB/s on C4D for mixed input. That is 3.2–4.0 times orlp (mixed and ASCII). orlp was 4.6–5.8 times the Base DFA on mixed input and 2.0–2.7 times on ASCII.
3. **Dip from 64KB+1 to 128 KB:** Auto reached 0.65–0.80 times (C4) and 0.79–0.90 times (C4D) the 1-Core figure. At 256 KB it reached 1.48–1.79 times, so the crossover lies between 128 KB and 256 KB (sizes in between were not measured). The cause is thought to be the overhead of OpenMP launch and synchronization, but it was not profiled.
4. **There is no ASCII fast path.** The branchless AVX2 version differs by less than 5% between mixed and ASCII input (its peak value is 153.15 GB/s, on C4D at 16 MB ASCII). The Base DFA is 2.1–2.3 times faster on ASCII. Implementations with a fast path may be much faster on ASCII-heavy input.
5. **Comparison with network bandwidth:** Auto at 16 MB and 128 MB (65.75–153.15 GB/s, using all 16 vCPUs) is 5–12 times the bandwidth of a 100 Gbps link, a level at which validation is unlikely to be the bottleneck (repeated in-memory measurement; real I/O not measured).
6. **The causes of the differences between sizes and machines have not been identified.** No hardware counters were measured. The 128 MB buffer on C4 is smaller than the L3 shown to the guest (260 MiB), so DRAM bandwidth alone cannot explain it. No claim is made about which size fits in which cache level.
7. **Source of the speed:** the scalar form of the stencil (0.34–0.43 GB/s) is slower than the Base DFA; the speed of this implementation comes from AVX2 and parallelization.
8. **Not yet compared:** direct comparison with other SIMD libraries such as simdutf is not yet included.

## 5. Independent verification (1 December 2026)

| Check | Cases | Result |
| :--- | ---: | :--- |
| Differential test against a separately written reference decoder (`-O3`, 1 thread; includes every 3-byte string at 5 placements) | 108,130,438 | 0 mismatches |
| Same harness under ASan + UBSan (inputs allocated at exact size, 1 thread) | 6,663,944 | 0 mismatches, 0 sanitizer findings |
| `-O3`, 4 threads, 64 KiB seams and large inputs (65,530 bytes and up) | 1,375,002 | 0 mismatches |
| Guard-page out-of-bounds access check | 6,904 | 0 violations |
| Cross-check against CPython's strict decoder (all 1–2 byte patterns, 1,000,000 random inputs) | about 1.39 million | 0 mismatches |

The checks were run on Ubuntu 24.04 / gcc 13.3.0 under WSL2. clang and MSVC were not checked. Testing is not a formal proof. Only short lengths and specific placements were covered exhaustively.
