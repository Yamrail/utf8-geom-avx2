// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 YamRail
//
// Throughput benchmark: baseline DFA, scalar stencil, AVX2 1-core, AVX2 auto.
//
// Build:
//   gcc -std=gnu11 -O3 -march=native -fopenmp -Iinclude -Ibench bench/utf8_geom_bench.c -o utf8_geom_bench
// Run:
//   OMP_PROC_BIND=true OMP_PLACES=cores ./utf8_geom_bench [mixed|ascii]
//
// Optional comparison with Orson Peters' shift-DFA (not distributed here, see NOTICE):
//   copy the C code from https://orlp.net/blog/utf8-dfa/ into
//   local_only/orlp_utf8.h (git-ignored; it must provide utf8_valid_up_to()),
//   then add -DENABLE_ORLP_BENCH -Ilocal_only. The GCP runner script does this
//   by itself when that file exists.
//
// Each figure is the median of 7 timed trials of at least 50 ms each.
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE) && !defined(_GNU_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>

#include "utf8_geom_avx2.h"
#include "utf8_reference.h"

#ifdef ENABLE_ORLP_BENCH
#include "orlp_utf8.h"
static int verify_utf8_orlp(const uint8_t *b, size_t n) { return utf8_valid_up_to(b, n) == n; }
#endif

#ifdef _WIN32
#include <windows.h>
static double now_sec(void) {
    LARGE_INTEGER freq, cnt;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&cnt);
    return (double)cnt.QuadPart / (double)freq.QuadPart;
}
#else
#include <time.h>
static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}
#endif

#ifdef _OPENMP
#include <omp.h>
#endif

typedef int (*validator)(const uint8_t *, size_t);

#define TRIALS 7
#define MIN_TRIAL_SEC 0.05

static int cmp_double(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static volatile unsigned g_sink;

static double measure_gbs(validator volatile fn, const uint8_t *buf, size_t n) {
    double r[TRIALS];
    size_t batch = (4u * 1024 * 1024) / n + 1;
    for (int t = 0; t < TRIALS; t++) {
        size_t calls = 0;
        double t0 = now_sec(), dt;
        do {
            for (size_t k = 0; k < batch; k++) g_sink += (unsigned)fn(buf, n);
            calls += batch;
            dt = now_sec() - t0;
        } while (dt < MIN_TRIAL_SEC);
        r[t] = (double)n * (double)calls / dt / 1e9;
    }
    qsort(r, TRIALS, sizeof r[0], cmp_double);
    return r[TRIALS / 2];
}

static void fill_sample(uint8_t *buf, size_t n, int ascii) {
    static const uint8_t pattern[] =
        "\x41\x42\x43\x31\x32\x33\x5F"
        "\xE4\xB8\x8D\xE5\xA4\x89\xE6\x9D\xA1\xE4\xBB\xB6\xE3\x81\xAE"
        "\xE5\xB9\xBE\xE4\xBD\x95\xE5\xAD\xA6\xE7\x9A\x84\xE6\xA4\x9C\xE8\xA8\xBC\x5F"
        "\xF0\x9F\x9A\x80\x5F";
    size_t plen = sizeof(pattern) - 1, pos = 0;
    if (!ascii) {
        for (; pos + plen <= n; pos += plen) memcpy(buf + pos, pattern, plen);
    }
    while (pos < n) buf[pos++] = 'A';
}

int main(int argc, char **argv) {
    int ascii = argc > 1 && strcmp(argv[1], "ascii") == 0;
    static const size_t sizes[] = { 4u << 10, 64u << 10, (64u << 10) + 1, 96u << 10,
                                    128u << 10, 256u << 10, 16u << 20, 128u << 20 };
    static const char *labels[] = { "4 KB", "64 KB", "64KB+1", "96 KB",
                                    "128 KB", "256 KB", "16 MB", "128 MB" };
    struct { const char *name; validator fn; } impl[] = {
        { "Base DFA",    verify_utf8_baseline_dfa },
        { "Scalar Geom", verify_utf8_geom_scalar },
        { "AVX2 1-Core", verify_utf8_geom_avx2_1core },
        { "AVX2 Auto",   verify_utf8_geom_avx2_auto },
#ifdef ENABLE_ORLP_BENCH
        { "orlp",        verify_utf8_orlp },
#endif
    };
    const int ni = (int)(sizeof impl / sizeof impl[0]);

#ifdef _OPENMP
    printf("OPENMP_MAX_THREADS: %d\n", omp_get_max_threads());
#else
    printf("OPENMP_MAX_THREADS: 1 (OpenMP disabled)\n");
#endif
    printf("CONTENT: %s   UNIT: GB/s (1e9 bytes per second)\n\n", ascii ? "ascii" : "mixed");
    printf("%-7s", "Size");
    for (int i = 0; i < ni; i++) printf(" | %11s", impl[i].name);
    printf("\n");

    for (int s = 0; s < (int)(sizeof sizes / sizeof sizes[0]); s++) {
        size_t n = sizes[s];
        uint8_t *buf = (uint8_t *)malloc(n);
        if (!buf) { fprintf(stderr, "out of memory\n"); return 1; }
        fill_sample(buf, n, ascii);
        printf("%-7s", labels[s]);
        for (int i = 0; i < ni; i++) {
            if (impl[i].fn(buf, n) != 1) { printf("\nFAIL: %s rejected valid input\n", impl[i].name); return 1; }
            printf(" | %11.2f", measure_gbs(impl[i].fn, buf, n));
            fflush(stdout);
        }
        printf("\n");
        free(buf);
    }
    return 0;
}
