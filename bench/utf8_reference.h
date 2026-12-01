// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 YamRail
//
// Scalar implementations shared by the benchmark and the tests:
//   - verify_utf8_baseline_dfa : sequential 8-state DFA
//   - verify_utf8_geom_scalar  : the 4-point stencil evaluated one byte at a time
#ifndef YAMRAIL_UTF8_REFERENCE_H
#define YAMRAIL_UTF8_REFERENCE_H

#include <stddef.h>
#include <stdint.h>

static int verify_utf8_baseline_dfa(const uint8_t *b, size_t n) {
    uint8_t state = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t c = b[i];
        switch (state) {
            case 0:
                if (c <= 0x7F) state = 0;
                else if (c >= 0xC2 && c <= 0xDF) state = 1;
                else if (c == 0xE0) state = 4;
                else if ((c >= 0xE1 && c <= 0xEC) || c == 0xEE || c == 0xEF) state = 2;
                else if (c == 0xED) state = 5;
                else if (c == 0xF0) state = 6;
                else if (c >= 0xF1 && c <= 0xF3) state = 3;
                else if (c == 0xF4) state = 7;
                else return 0;
                break;
            case 1: case 2: case 3:
                if ((c & 0xC0) != 0x80) return 0;
                state--;
                break;
            case 4:
                if (c < 0xA0 || c > 0xBF) return 0;
                state = 1;
                break;
            case 5:
                if (c < 0x80 || c > 0x9F) return 0;
                state = 1;
                break;
            case 6:
                if (c < 0x90 || c > 0xBF) return 0;
                state = 2;
                break;
            case 7:
                if (c < 0x80 || c > 0x8F) return 0;
                state = 2;
                break;
        }
    }
    return state == 0;
}

static inline uint8_t yr_utf8_scalar_point(uint8_t b0, uint8_t b1, uint8_t b2, uint8_t b3) {
    uint8_t err_byte  = (b0 == 0xC0) | (b0 == 0xC1) | (b0 >= 0xF5);
    uint8_t is_cont   = ((b0 & 0xC0) == 0x80);
    uint8_t req_cont  = (b1 >= 0xC2) | (b2 >= 0xE0) | (b3 >= 0xF0);
    uint8_t err_len   = is_cont ^ req_cont;
    uint8_t err_range = ((b1 == 0xE0) & (b0 <  0xA0)) |
                        ((b1 == 0xED) & (b0 >= 0xA0)) |
                        ((b1 == 0xF0) & (b0 <  0x90)) |
                        ((b1 == 0xF4) & (b0 >= 0x90));
    return err_byte | err_len | err_range;
}

static int verify_utf8_geom_scalar(const uint8_t *b, size_t n) {
    uint8_t err = 0, p1 = 0, p2 = 0, p3 = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t c = b[i];
        err |= yr_utf8_scalar_point(c, p1, p2, p3);
        p3 = p2;
        p2 = p1;
        p1 = c;
    }
    err |= (p1 >= 0xC2) | (p2 >= 0xE0) | (p3 >= 0xF0);
    return err == 0;
}

#endif // YAMRAIL_UTF8_REFERENCE_H
