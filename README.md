# utf8-geom-avx2

[English](#english) / [日本語](#日本語)

## English

An AVX2 UTF-8 validator written as a 4-point stencil over
`(b[i-3], b[i-2], b[i-1], b[i])`, with a 64 KiB chunked OpenMP path (3-byte
halo) that is used automatically for buffers larger than 64 KiB.

The vector kernel follows the table-lookup technique of
[Keiser & Lemire](https://arxiv.org/abs/2010.03090); see [NOTICE](NOTICE).
For production use, look at [simdutf](https://github.com/simdutf/simdutf).

### Quickstart

```c
#include "utf8_geom_avx2.h"
int ok = verify_utf8_geom_avx2_auto(data, len);   /* 1 = well-formed UTF-8 */
```

```sh
gcc -std=gnu11 -O3 -mavx2 -fopenmp -Iinclude -Ibench tests/fuzz_diff_test.c -o fuzz_diff_test && ./fuzz_diff_test
gcc -std=gnu11 -O3 -march=native -fopenmp -Iinclude -Ibench bench/utf8_geom_bench.c -o utf8_geom_bench
OMP_PROC_BIND=true OMP_PLACES=cores ./utf8_geom_bench mixed   # or: ascii
```

### Correctness

An earlier revision accepted some ill-formed input: a forbidden lead byte
(`C0`, `C1`, `F5`–`FF`) in the last position of a 32-byte block, followed by
fewer than 32 more bytes, was not rejected (for example, 31 × `A`, `C0 AF`).
The original 12-case suite did not catch it. It is fixed here and covered by a
regression test and a differential test against a scalar DFA.

Independent verification of the fixed code (2026-12-01):

| Check | Cases | Result |
| --- | ---: | --- |
| Differential vs. a separate reference decoder, `-O3`, 1 thread (includes every 3-byte string at 5 placements) | 108,130,438 | 0 mismatches |
| Same harness under ASan + UBSan, buffers allocated at exact size, 1 thread | 6,663,944 | 0 mismatches, no sanitizer findings |
| `-O3`, 4 threads, 64 KiB seams and large inputs (65,530 bytes and up) | 1,375,002 | 0 mismatches |
| Guard-page out-of-bounds runs | 6,904 | 0 violations |
| CPython strict UTF-8 decoder cross-check (all 1–2 byte strings, 1,000,000 random inputs) | about 1.39 million | 0 mismatches |

Testing is evidence, not a formal proof.

Details are in the [technical report (English)](report/TECHNICAL_REPORT_EN.md).
The [Japanese version](report/TECHNICAL_REPORT.md) is authoritative.

### Benchmark (GCP, 16 vCPU Spot VMs, GB/s, mixed / ASCII)

Median of 7 trials of at least 50 ms, same buffer read repeatedly, no real I/O.
**"AVX2 Auto" runs on one core up to 64 KiB and uses OpenMP (16 threads
available, at most one working thread per 64 KiB chunk) above that; every other
column is single-threaded.** Speed ratios against Auto above 64 KiB therefore
compare multi-threaded with single-threaded code.

| Size | Machine | Base DFA (1T) | orlp shift-DFA (1T) | AVX2 (1T) | AVX2 Auto |
| --- | --- | ---: | ---: | ---: | ---: |
| 4 KB | C4 | 0.90 / 2.03 | 4.43 / 4.46 | 17.37 / 17.41 | 17.28 / 17.31 |
| 4 KB | C4D | 0.92 / 1.96 | 5.17 / 4.94 | 19.96 / 19.88 | 20.61 / 20.43 |
| 64 KB | C4 | 0.93 / 2.05 | 4.51 / 4.51 | 17.47 / 17.47 | 17.53 / 17.52 |
| 64 KB | C4D | 0.95 / 1.97 | 5.47 / 5.19 | 20.09 / 19.85 | 20.72 / 20.53 |
| 64KB+1 | C4 | 0.93 / 2.05 | 4.51 / 4.51 | 17.45 / 17.45 | 11.37 / 11.33 |
| 64KB+1 | C4D | 0.93 / 1.97 | 5.24 / 5.20 | 19.98 / 19.96 | 15.86 / 15.88 |
| 96 KB | C4 | 0.92 / 2.05 | 4.51 / 4.50 | 17.48 / 17.49 | 12.91 / 12.95 |
| 96 KB | C4D | 0.90 / 1.96 | 4.96 / 5.26 | 19.61 / 19.77 | 16.76 / 16.86 |
| 128 KB | C4 | 0.93 / 2.05 | 4.52 / 4.41 | 17.91 / 17.49 | 14.36 / 13.90 |
| 128 KB | C4D | 0.93 / 1.98 | 5.24 / 5.24 | 19.57 / 19.89 | 17.06 / 17.84 |
| 256 KB | C4 | 0.94 / 2.05 | 4.30 / 4.51 | 17.33 / 17.35 | 25.63 / 26.01 |
| 256 KB | C4D | 0.90 / 1.98 | 5.21 / 5.20 | 19.39 / 19.93 | 34.21 / 35.58 |
| 16 MB | C4 | 0.92 / 2.04 | 4.47 / 4.41 | 15.55 / 15.60 | 126.05 / 128.25 |
| 16 MB | C4D | 0.94 / 2.00 | 5.30 / 5.32 | 19.80 / 20.06 | 149.92 / 153.15 |
| 128 MB | C4 | 0.92 / 2.04 | 4.24 / 4.14 | 13.67 / 13.77 | 93.42 / 91.37 |
| 128 MB | C4D | 0.92 / 2.02 | 5.35 / 5.27 | 19.58 / 19.94 | 66.13 / 65.75 |

C4 = `c4-standard-16` (Xeon Platinum 8581C), C4D = `c4d-standard-16` (EPYC 9B45).
Raw logs: [`data/gcp_rebench_20261201_140834/`](data/gcp_rebench_20261201_140834/); CSV:
[`data/benchmark_summary_auto.csv`](data/benchmark_summary_auto.csv). "orlp
shift-DFA" is [Orson Peters' automaton](https://orlp.net/blog/utf8-dfa/), a
scalar method; its code is not included here.

![Throughput comparison](report/throughput_comparison.png)

- **Just above 64 KiB, Auto is slower than one core.** From 64 KiB + 1 to
  128 KiB it reached 0.65–0.80× (C4) and 0.79–0.90× (C4D) of the 1-core
  figure, most likely because of OpenMP launch and synchronization overhead (not
  profiled). It is faster again at 256 KiB, so the crossover lies between
  128 KiB and 256 KiB.
- **No ASCII fast path.** The AVX2 figures differ by less than 5% between mixed
  and ASCII input (peak 153.15 GB/s, C4D, 16 MB, ASCII, Auto), while the baseline
  DFA is 2.1–2.3× faster on ASCII. Validators with an ASCII fast path are likely
  to be much faster on ASCII-heavy input.
- At 16 MB and 128 MB, Auto reached 65.75–153.15 GB/s using all 16 vCPUs, about
  5–12 times the bandwidth of a 100 Gbps link, so validation is unlikely to be
  the bottleneck there (repeated in-memory measurement; real I/O not measured).

### Caveats

- AVX2 is required at compile time and run time. "Auto" selects by input size
  only; there is no run-time CPUID dispatch.
- No direct benchmark against other SIMD validators (such as simdutf) yet.
- One run per machine type; run-to-run variation was not evaluated.
- Without `-fopenmp` the large-buffer path runs on one thread.
- Not checked with MSVC.

### License

AGPL-3.0-only. Using the header in your program places AGPL obligations on it.

## 日本語

`(b[i-3], b[i-2], b[i-1], b[i])` の4点ステンシルとして書いた AVX2 版 UTF-8
検証器です。64 KiB を超える入力は、直前3バイトのハローを付けた 64 KiB
チャンクに分けて OpenMP で並列処理します(サイズによる自動切り替え)。

ベクトル部は Keiser & Lemire のテーブル参照手法の系譜にあり、新手法とは
主張しません([NOTICE](NOTICE))。実運用には simdutf などを検討してください。

### 正当性について

以前の版には、禁止された先頭バイト(`C0`、`C1`、`F5`〜`FF`)が32バイト
ブロックの末尾にあり、後続が32バイト未満の場合に不正な入力を受理する不具合が
ありました(例: `A` を31個 + `C0 AF`)。当初の12件のテストでは検出できません
でした。本版では修正し、回帰テストとスカラー DFA との差分テストを追加して
います。独立検証の件数は上の表(English)と
[技術短報](report/TECHNICAL_REPORT.md)にあり、いずれも不一致は0件です。
テストは形式的な証明ではありません。

技術短報は[日本語版](report/TECHNICAL_REPORT.md)が正本、
[英語版](report/TECHNICAL_REPORT_EN.md)が副本です。

### 性能の要点(上の表は修正版の GCP 計測、中央値)

- 64 KiB 超の "Auto" は OpenMP(16スレッド利用可能、実際に働くのは最大で
  チャンク数まで)、他の列は1スレッドです。64 KiB 超の Auto の倍率は、
  マルチスレッドとシングルスレッドの比較です。
- 64 KiB+1 〜 128 KiB では Auto が1コアより遅くなります(C4 で 0.65〜0.80倍、
  C4D で 0.79〜0.90倍)。OpenMP の起動・同期の負荷と考えられます(未計測)。
  逆転点は 128 KiB と 256 KiB の間です。
- ASCII 高速パスはありません。AVX2 版は混在入力と ASCII の差が5%未満、
  Base DFA は ASCII で 2.1〜2.3倍になります。
- 16 MB・128 MB の Auto は 65.75〜153.15 GB/s(全16 vCPU 使用)。100 Gbps
  回線帯域の5〜12倍にあたり、検証処理が律速になりにくい水準です
  (メモリ反復計測・実I/O未計測)。
- 他の SIMD 検証器(simdutf など)との直接比較はまだありません。
- 実行には AVX2 対応 CPU が必要です。"Auto" は入力サイズで分岐するだけで、
  実行時の CPU 判定はしません。

### ライセンス

AGPL-3.0-only です。ヘッダを組み込んだプログラムにも AGPL の義務が及びます。
