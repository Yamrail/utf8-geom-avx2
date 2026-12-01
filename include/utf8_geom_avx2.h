// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 YamRail
//
// Header-only AVX2 UTF-8 validator with size-based auto-dispatch:
//   n <= 64 KiB : single core
//   n >  64 KiB : 64 KiB chunks, each seeded with the 3 preceding bytes
//                 (OpenMP if compiled with -fopenmp, sequential otherwise)
//
// Prior art: the three-nibble-table vpshufb classification and the saturating
// subtraction continuation check follow the technique of Keiser & Lemire,
// "Validating UTF-8 In Less Than One Instruction Per Byte" (2020). See NOTICE.
//
// Requires AVX2 at compile time AND at run time. There is no CPU-feature
// dispatch: "auto" selects by buffer size only.
#ifndef YAMRAIL_UTF8_GEOM_AVX2_H
#define YAMRAIL_UTF8_GEOM_AVX2_H

#include <stddef.h>
#include <stdint.h>
#include <immintrin.h>

#if !defined(__AVX2__)
#error "utf8_geom_avx2.h requires AVX2 (compile with -mavx2 or /arch:AVX2)"
#endif

#define YR_UTF8_CHUNK_SIZE ((size_t)65536)

// Scalar evaluation of one position: b0 is the current byte, b1..b3 precede it.
// b1 is checked for forbidden lead bytes too: when b1 was the last byte of a
// 32-byte vector block (or of the previous chunk), the vector loop has not yet
// classified it, because it classifies a lead byte only together with its
// successor.
static inline uint8_t yr_utf8_eval_point(uint8_t b0, uint8_t b1, uint8_t b2, uint8_t b3) {
    uint8_t err_byte  = (b0 == 0xC0) | (b0 == 0xC1) | (b0 >= 0xF5) |
                        (b1 == 0xC0) | (b1 == 0xC1) | (b1 >= 0xF5);
    uint8_t is_cont   = ((b0 & 0xC0) == 0x80);
    uint8_t req_cont  = (b1 >= 0xC0) | (b2 >= 0xE0) | (b3 >= 0xF0);
    uint8_t err_len   = is_cont ^ req_cont;
    uint8_t err_range = ((b1 == 0xE0) & (b0 <  0xA0)) |
                        ((b1 == 0xED) & (b0 >= 0xA0)) |
                        ((b1 == 0xF0) & (b0 <  0x90)) |
                        ((b1 == 0xF4) & (b0 >= 0x90));
    return err_byte | err_len | err_range;
}

// Validates b[0..n) given the three bytes that precede it (0 at start of input).
// Returns non-zero on error. Does not check truncation at the end of input.
static inline uint8_t yr_utf8_chunk(const uint8_t *__restrict b, size_t n,
                                    uint8_t prev1_in, uint8_t prev2_in, uint8_t prev3_in) {
    const __m256i t1_prev1_high = _mm256_setr_epi8(
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x00,0x0C,0x32,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x00,0x0C,0x32
    );
    const __m256i t2_prev1_low = _mm256_setr_epi8(
        0x15,0x01,0x00,0x00,0x20,0x02,0x02,0x02,0x02,0x02,0x02,0x02,0x02,0x0A,0x02,0x02,
        0x15,0x01,0x00,0x00,0x20,0x02,0x02,0x02,0x02,0x02,0x02,0x02,0x02,0x0A,0x02,0x02
    );
    const __m256i t3_curr_high = _mm256_setr_epi8(
        0x17,0x17,0x17,0x17,0x17,0x17,0x17,0x17,0x17,0x27,0x2B,0x2B,0x2B,0x2B,0x2B,0x2B,
        0x17,0x17,0x17,0x17,0x17,0x17,0x17,0x17,0x17,0x27,0x2B,0x2B,0x2B,0x2B,0x2B,0x2B
    );

    const __m256i mask_0f  = _mm256_set1_epi8(0x0F);
    const __m256i mask_c0  = _mm256_set1_epi8((char)0xC0);
    const __m256i mask_80  = _mm256_set1_epi8((char)0x80);
    const __m256i lim_bf   = _mm256_set1_epi8((char)0xBF);
    const __m256i lim_df   = _mm256_set1_epi8((char)0xDF);
    const __m256i lim_ef   = _mm256_set1_epi8((char)0xEF);
    const __m256i zero     = _mm256_setzero_si256();

    uint8_t init_prev[32] = {0};
    init_prev[29] = prev3_in;
    init_prev[30] = prev2_in;
    init_prev[31] = prev1_in;
    __m256i prev = _mm256_loadu_si256((const __m256i *)init_prev);
    __m256i err_acc = zero;

    size_t i = 0;
    for (; i + 32 <= n; i += 32) {
        __m256i curr = _mm256_loadu_si256((const __m256i *)(b + i));

        __m256i prev_half = _mm256_permute2x128_si256(prev, curr, 0x21);
        __m256i prev1 = _mm256_alignr_epi8(curr, prev_half, 15);
        __m256i prev2 = _mm256_alignr_epi8(curr, prev_half, 14);
        __m256i prev3 = _mm256_alignr_epi8(curr, prev_half, 13);

        __m256i sc1 = _mm256_subs_epu8(prev1, lim_bf);
        __m256i sc2 = _mm256_subs_epu8(prev2, lim_df);
        __m256i sc3 = _mm256_subs_epu8(prev3, lim_ef);
        __m256i must_be_cont = _mm256_or_si256(_mm256_or_si256(sc1, sc2), sc3);
        __m256i is_not_req   = _mm256_cmpeq_epi8(must_be_cont, zero);
        __m256i is_cont      = _mm256_cmpeq_epi8(_mm256_and_si256(curr, mask_c0), mask_80);
        __m256i err_len      = _mm256_cmpeq_epi8(is_not_req, is_cont);

        __m256i p1_hi = _mm256_and_si256(_mm256_srli_epi16(prev1, 4), mask_0f);
        __m256i p1_lo = _mm256_and_si256(prev1, mask_0f);
        __m256i c_hi  = _mm256_and_si256(_mm256_srli_epi16(curr, 4), mask_0f);

        __m256i v1 = _mm256_shuffle_epi8(t1_prev1_high, p1_hi);
        __m256i v2 = _mm256_shuffle_epi8(t2_prev1_low,  p1_lo);
        __m256i v3 = _mm256_shuffle_epi8(t3_curr_high,  c_hi);
        __m256i err_range = _mm256_and_si256(_mm256_and_si256(v1, v2), v3);

        err_acc = _mm256_or_si256(err_acc, _mm256_or_si256(err_len, err_range));
        prev = curr;
    }

    uint8_t scalar_err = !_mm256_testz_si256(err_acc, err_acc);

    uint8_t p1 = (i >= 1) ? b[i - 1] : prev1_in;
    uint8_t p2 = (i >= 2) ? b[i - 2] : (i == 1 ? prev1_in : prev2_in);
    uint8_t p3 = (i >= 3) ? b[i - 3] : (i == 2 ? prev1_in : (i == 1 ? prev2_in : prev3_in));

    for (; i < n; i++) {
        uint8_t c = b[i];
        scalar_err |= yr_utf8_eval_point(c, p1, p2, p3);
        p3 = p2;
        p2 = p1;
        p1 = c;
    }
    return scalar_err;
}

// Non-zero if the input ends in the middle of a multi-byte sequence.
static inline uint8_t yr_utf8_terminal_closure(const uint8_t *b, size_t n) {
    uint8_t e1 = (n >= 1) ? b[n - 1] : 0;
    uint8_t e2 = (n >= 2) ? b[n - 2] : 0;
    uint8_t e3 = (n >= 3) ? b[n - 3] : 0;
    return (e1 >= 0xC0) | (e2 >= 0xE0) | (e3 >= 0xF0);
}

// Returns 1 if b[0..n) is well-formed UTF-8, otherwise 0.
static inline int verify_utf8_geom_avx2_1core(const uint8_t *b, size_t n) {
    uint8_t err = yr_utf8_chunk(b, n, 0, 0, 0);
    err |= yr_utf8_terminal_closure(b, n);
    return err == 0;
}

// Same contract as above; splits buffers larger than 64 KiB into chunks.
static inline int verify_utf8_geom_avx2_auto(const uint8_t *b, size_t n) {
    const size_t chunk_size = YR_UTF8_CHUNK_SIZE;
    if (n <= chunk_size) {
        return verify_utf8_geom_avx2_1core(b, n);
    }

    uint8_t total_err = 0;
    ptrdiff_t num_chunks = (ptrdiff_t)(n / chunk_size + (n % chunk_size != 0));

#ifdef _OPENMP
    #pragma omp parallel for reduction(|:total_err) schedule(static)
#endif
    for (ptrdiff_t c = 0; c < num_chunks; c++) {
        size_t start = (size_t)c * chunk_size;
        size_t len   = (n - start >= chunk_size) ? chunk_size : (n - start);
        uint8_t p1 = (start >= 1) ? b[start - 1] : 0;
        uint8_t p2 = (start >= 2) ? b[start - 2] : 0;
        uint8_t p3 = (start >= 3) ? b[start - 3] : 0;
        total_err |= yr_utf8_chunk(b + start, len, p1, p2, p3);
    }

    total_err |= yr_utf8_terminal_closure(b, n);
    return total_err == 0;
}

#endif // YAMRAIL_UTF8_GEOM_AVX2_H
