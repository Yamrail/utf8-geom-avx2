// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 YamRail
//
// 1) 12-case falsification suite   2) regression cases for the 32-byte seam
// 3) differential fuzz test: baseline DFA vs scalar stencil vs AVX2 1-core vs AVX2 auto
//
// Every buffer is allocated at its exact length so that AddressSanitizer
// reports any out-of-bounds read.
//
//   gcc -std=gnu11 -O3 -mavx2 -fopenmp -Iinclude -Ibench tests/fuzz_diff_test.c -o fuzz_diff_test
//   ./fuzz_diff_test [seed]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>

#include "utf8_geom_avx2.h"
#include "utf8_reference.h"

static unsigned long long n_cases, n_mismatch;

static int check(const uint8_t *b, size_t n) {
    int d = verify_utf8_baseline_dfa(b, n);
    int s = verify_utf8_geom_scalar(b, n);
    int g = verify_utf8_geom_avx2_1core(b, n);
    int a = verify_utf8_geom_avx2_auto(b, n);
    n_cases++;
    if (s != d || g != d || a != d) {
        if (n_mismatch++ < 10) {
            fprintf(stderr, "MISMATCH n=%zu dfa=%d scalar=%d avx2_1c=%d avx2_auto=%d\n", n, d, s, g, a);
        }
    }
    return d;
}

static int expect(const char *name, const uint8_t *src, size_t n, int expected) {
    uint8_t *b = (uint8_t *)malloc(n ? n : 1);
    if (!b) exit(2);
    memcpy(b, src, n);
    unsigned long long before = n_mismatch;
    int ok = check(b, n) == expected && n_mismatch == before;
    if (!ok) printf("[FAIL] %s\n", name);
    free(b);
    return ok;
}

#define LIT(s) (const uint8_t *)(s), (sizeof(s) - 1)

static int falsification_suite(void) {
    int pass = 0;
    pass += expect("valid_mixed_utf8", LIT("ABC123_\xE4\xB8\x8D\xE5\xA4\x89\xE6\x9D\xA1\xE4\xBB\xB6_\xF0\x9F\x9A\x80"), 1);
    pass += expect("empty_buffer", LIT(""), 1);
    pass += expect("overlong_2byte_C0_AF", LIT("A\xC0\xAF" "B"), 0);
    pass += expect("overlong_3byte_E0_9F_BF", LIT("A\xE0\x9F\xBF" "B"), 0);
    pass += expect("surrogate_ED_A0_80", LIT("A\xED\xA0\x80" "B"), 0);
    pass += expect("overlong_4byte_F0_8F_BF_BF", LIT("A\xF0\x8F\xBF\xBF" "B"), 0);
    pass += expect("above_unicode_max_F4_90_80_80", LIT("A\xF4\x90\x80\x80" "B"), 0);
    pass += expect("truncated_tail_E3_81", LIT("A\xE3\x81"), 0);
    pass += expect("trailing_single_forbidden_F5", LIT("AB\xF5"), 0);

    uint8_t lane[64];
    memset(lane, 'A', sizeof lane);
    memcpy(lane + 30, "\xF0\x9F\x9A\x80", 4);
    pass += expect("valid_multibyte_crossing_32B_avx2_lane", lane, sizeof lane, 1);

    size_t len = 65536 + 16;
    uint8_t *seam = (uint8_t *)malloc(len);
    if (!seam) exit(2);
    memset(seam, 'A', len);
    memcpy(seam + 65534, "\xF0\x9F\x9A\x80", 4);
    pass += expect("valid_multibyte_crossing_64KB_seam", seam, len, 1);
    seam[65536] = 0x41;
    pass += expect("corrupt_multibyte_crossing_64KB_seam", seam, len, 0);
    free(seam);
    return pass;
}

// A forbidden lead byte as the last byte of a 32-byte block, followed by a tail.
static int regression_suite(void) {
    static const struct { const char *name; const char *seq; } R[] = {
        { "seam_C0_AF", "\xC0\xAF" }, { "seam_C1_BF", "\xC1\xBF" }, { "seam_C0_80", "\xC0\x80" },
        { "seam_F5_80_80_80", "\xF5\x80\x80\x80" }, { "seam_F7_BF_BF_BF", "\xF7\xBF\xBF\xBF" },
        { "seam_FF_80_80_80", "\xFF\x80\x80\x80" },
    };
    static const size_t at[] = { 31, 63, 65535, 65567 };
    int ok = 1;
    for (size_t r = 0; r < sizeof R / sizeof R[0]; r++) {
        for (size_t k = 0; k < sizeof at / sizeof at[0]; k++) {
            size_t m = strlen(R[r].seq), n = at[k] + m;
            uint8_t *b = (uint8_t *)malloc(n);
            if (!b) exit(2);
            memset(b, 'A', n);
            memcpy(b + at[k], R[r].seq, m);
            ok &= expect(R[r].name, b, n, 0);
            free(b);
        }
    }
    return ok;
}

static uint64_t rs;
static uint64_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }

static const char *INJECT[] = {
    "\xC0", "\xC1", "\xED", "\xE0", "\xF0", "\xF4", "\xF5", "\xF6", "\xF7", "\xF8", "\xF9",
    "\xFA", "\xFB", "\xFC", "\xFD", "\xFE", "\xFF", "\x80", "\xC0\xAF", "\xC1\xBF",
    "\xE0\x9F\xBF", "\xED\xA0\x80", "\xF0\x8F\xBF\xBF", "\xF4\x90\x80\x80", "\xF5\x80\x80\x80",
    "\xC2\x80", "\xE0\xA0\x80", "\xED\x9F\xBF", "\xF0\x90\x80\x80", "\xF4\x8F\xBF\xBF",
};
#define N_INJECT (sizeof INJECT / sizeof INJECT[0])

static void fill_valid(uint8_t *b, size_t n) {
    static const char *U[] = { "a", "\xC3\xA9", "\xE3\x81\x82", "\xF0\x9F\x9A\x80" };
    int ascii_bias = (int)(rnd() % 101);
    size_t i = 0;
    while (i < n) {
        int k = (int)(rnd() % 100) < ascii_bias ? 0 : (int)(rnd() % 4);
        size_t w = (size_t)k + 1;
        if (i + w > n) { b[i++] = 'z'; continue; }
        memcpy(b + i, U[k], w);
        i += w;
    }
}

static void fuzz_length(size_t n, int rounds) {
    uint8_t *b = (uint8_t *)malloc(n ? n : 1);
    if (!b) exit(2);
    for (int r = 0; r < rounds; r++) {
        fill_valid(b, n);
        if (n > 0) {
            int muts = (int)(rnd() % 4);
            for (int m = 0; m < muts; m++) {
                size_t pos;
                switch (rnd() % 4) {
                    case 0:  pos = rnd() % n; break;
                    case 1:  pos = (rnd() % (n / 32 + 1)) * 32 + rnd() % 8 - 4; break; // lane
                    case 2:  pos = 65536 + rnd() % 10 - 5; break;                      // chunk
                    default: pos = n - 1 - rnd() % 40; break;                          // tail
                }
                if (pos >= n) pos = rnd() % n;
                if (rnd() % 8 == 0) { b[pos] = (uint8_t)rnd(); continue; }
                const char *s = INJECT[rnd() % N_INJECT];
                size_t len = strlen(s);
                if (pos + len > n) len = n - pos;
                memcpy(b + pos, s, len);
            }
        }
        check(b, n);
    }
    free(b);
}

// Exhaustive placement of every injection sequence at lane boundaries of short buffers.
static void sweep_boundaries(void) {
    for (size_t n = 1; n <= 256; n++) {
        uint8_t *b = (uint8_t *)malloc(n);
        if (!b) exit(2);
        for (size_t off = 0; off < n; off++) {
            if ((off + 4) % 32 > 8 && off + 6 < n) continue;
            for (size_t p = 0; p < N_INJECT; p++) {
                size_t len = strlen(INJECT[p]);
                if (off + len > n) len = n - off;
                memset(b, 'A', n);
                memcpy(b + off, INJECT[p], len);
                check(b, n);
            }
        }
        free(b);
    }
}

int main(int argc, char **argv) {
    rs = (argc > 1 ? strtoull(argv[1], NULL, 0) : 0x9E3779B97F4A7C15ULL) | 1;

    int pass = falsification_suite();
    printf("FALSIFICATION_SUITE: %d/12 %s\n", pass, pass == 12 ? "PASSED" : "FAILED");
    int reg = regression_suite();
    printf("SEAM_REGRESSION: %s\n", reg ? "PASSED" : "FAILED");

    unsigned long long before = n_cases;
    sweep_boundaries();
    for (size_t n = 0; n <= 256; n++) fuzz_length(n, 400);
    for (size_t n = 65530; n <= 65560; n++) fuzz_length(n, 400);
    for (size_t n = 131066; n <= 131106; n++) fuzz_length(n, 50);
    printf("DIFFERENTIAL_CASES: %llu\n", n_cases - before);
    printf("MISMATCHES: %llu\n", n_mismatch);

    return (pass == 12 && reg && n_mismatch == 0) ? 0 : 1;
}
