/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "protocols/DSTAR/DstarFec.h"

const uint8_t dstarSlowScramble[DSTAR_DV_SLOW_BYTES] = {
    0x70u, 0x4Fu, 0x93u
};

const uint8_t dstarDataSync[DSTAR_DV_SLOW_BYTES] = {
    0x55u, 0x2Du, 0x16u
};

const uint8_t dstarEotSync[6] = {
    0x55u, 0x55u, 0x55u, 0x55u, 0xC8u, 0x7Au
};

const uint8_t dstarSilenceAmbe[DSTAR_DV_VOICE_BYTES] = {
    0x9Eu, 0x8Du, 0x32u, 0x88u, 0x26u, 0x1Au, 0x3Fu, 0x61u, 0xE8u
};

/* =========================================================================
 * CRC-16-CCITT (X.25 / reversed poly 0x8408)
 * ========================================================================= */

uint16_t dstarFec_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFFu;
    if (data == NULL)
        return (uint16_t)(crc ^ 0xFFFFu);

    for (size_t i = 0u; i < len; i++) {
        crc ^= (uint16_t)data[i];
        for (int b = 0; b < 8; b++) {
            if ((crc & 1u) != 0u)
                crc = (uint16_t)((crc >> 1) ^ 0x8408u);
            else
                crc = (uint16_t)(crc >> 1);
        }
    }

    return (uint16_t)(crc ^ 0xFFFFu);
}

bool dstarFec_crc16Check(const uint8_t *data, size_t lenWithCrc)
{
    if (data == NULL || lenWithCrc < 2u)
        return false;

    uint16_t calc = dstarFec_crc16(data, lenWithCrc - 2u);
    uint16_t rx   = (uint16_t)data[lenWithCrc - 2u]
                  | (uint16_t)((uint16_t)data[lenWithCrc - 1u] << 8);
    return calc == rx;
}

void dstarFec_addCrc16(uint8_t *data, size_t lenWithCrc)
{
    if (data == NULL || lenWithCrc < 2u)
        return;

    uint16_t crc = dstarFec_crc16(data, lenWithCrc - 2u);
    data[lenWithCrc - 2u] = (uint8_t)(crc & 0xFFu);
    data[lenWithCrc - 1u] = (uint8_t)((crc >> 8) & 0xFFu);
}

/* =========================================================================
 * Header PN7 Scrambler (x^7 + x^4 + 1, init 0x7F)
 * ========================================================================= */

void dstarFec_scrambleHeader(uint8_t bits660[DSTAR_HDR_BITS])
{
    if (bits660 == NULL)
        return;

    uint8_t s = 0x7Fu;
    for (size_t i = 0u; i < DSTAR_HDR_BITS; i++) {
        uint8_t pn = (uint8_t)(((s >> 6) ^ (s >> 3)) & 1u);
        s = (uint8_t)(((s << 1) | pn) & 0x7Fu);
        bits660[i] = (uint8_t)((bits660[i] & 1u) ^ pn);
    }
}

void dstarFec_descrambleHeaderSoft(int8_t soft660[DSTAR_HDR_BITS])
{
    if (soft660 == NULL)
        return;

    uint8_t s = 0x7Fu;
    for (size_t i = 0u; i < DSTAR_HDR_BITS; i++) {
        uint8_t pn = (uint8_t)(((s >> 6) ^ (s >> 3)) & 1u);
        s = (uint8_t)(((s << 1) | pn) & 0x7Fu);
        if (pn != 0u) {
            int v = -(int)soft660[i];
            if (v > 127)
                v = 127;
            soft660[i] = (int8_t)v;
        }
    }
}

/* =========================================================================
 * Header 24x28 / 24x27 Interleaver & Deinterleaver (660 bits)
 * ========================================================================= */

static inline size_t interleaveWirePos(size_t codedIdx)
{
    size_t row = codedIdx % 24u;
    size_t col = codedIdx / 24u;
    if (row < 12u)
        return row * 28u + col;
    return 336u + (row - 12u) * 27u + col;
}

void dstarFec_interleaveHeader(const uint8_t in660[DSTAR_HDR_BITS],
                               uint8_t out660[DSTAR_HDR_BITS])
{
    if (in660 == NULL || out660 == NULL)
        return;

    for (size_t k = 0u; k < DSTAR_HDR_BITS; k++)
        out660[interleaveWirePos(k)] = (uint8_t)(in660[k] & 1u);
}

void dstarFec_deinterleaveHeaderSoft(const int8_t in660[DSTAR_HDR_BITS],
                                     int8_t out660[DSTAR_HDR_BITS])
{
    if (in660 == NULL || out660 == NULL)
        return;

    for (size_t k = 0u; k < DSTAR_HDR_BITS; k++)
        out660[k] = in660[interleaveWirePos(k)];
}

/* =========================================================================
 * Header K=3 Rate-1/2 Convolutional Encoder & Soft-Decision Viterbi Decoder
 * ========================================================================= */

void dstarFec_convEncodeHeader(const uint8_t hdr41[DSTAR_HDR_BYTES],
                               uint8_t coded660[DSTAR_HDR_BITS])
{
    if (hdr41 == NULL || coded660 == NULL)
        return;

    uint8_t d1 = 0u;
    uint8_t d2 = 0u;

    for (size_t k = 0u; k < 330u; k++) {
        uint8_t d = 0u;
        if (k < 328u)
            d = (uint8_t)((hdr41[k >> 3] >> (k & 7u)) & 1u);

        coded660[2u * k]      = (uint8_t)(d ^ d1 ^ d2);
        coded660[2u * k + 1u] = (uint8_t)(d ^ d2);

        d2 = d1;
        d1 = d;
    }
}

void dstarFec_viterbiDecodeHeader(const int8_t soft660[DSTAR_HDR_BITS],
                                  uint8_t hdr41[DSTAR_HDR_BYTES])
{
    if (soft660 == NULL || hdr41 == NULL)
        return;

    /*
     * 4-state trellis: state = (d1 << 1) | d2, where d1 = d(k-1), d2 = d(k-2).
     * Transition on input bit d in {0, 1}:
     *   nextState = (d << 1) | (state >> 1)
     *   g1 = d ^ d1 ^ d2,  g2 = d ^ d2
     * Distance metric per soft bit s in [-128..+127]:
     *   expected 0 -> (128 + s), expected 1 -> (128 - s), range [0..256].
     */
    const int32_t INF = 1000000;
    int32_t pm[4] = { 0, INF, INF, INF };
    uint8_t prevState[330];

    for (size_t k = 0u; k < 330u; k++) {
        int32_t s0 = (int32_t)soft660[2u * k];
        int32_t s1 = (int32_t)soft660[2u * k + 1u];
        int32_t nextPm[4] = { INF, INF, INF, INF };
        uint8_t packed = 0u;
        uint8_t maxD = (k < 328u) ? 1u : 0u; /* Last 2 bits are flush zeros */

        for (uint8_t st = 0u; st < 4u; st++) {
            if (pm[st] >= INF)
                continue;
            uint8_t d1 = (uint8_t)((st >> 1) & 1u);
            uint8_t d2 = (uint8_t)(st & 1u);

            for (uint8_t d = 0u; d <= maxD; d++) {
                uint8_t g1 = (uint8_t)(d ^ d1 ^ d2);
                uint8_t g2 = (uint8_t)(d ^ d2);
                int32_t m0 = g1 ? (128 - s0) : (128 + s0);
                int32_t m1 = g2 ? (128 - s1) : (128 + s1);
                int32_t cand = pm[st] + m0 + m1;
                uint8_t ns = (uint8_t)((d << 1) | d1);

                if (cand < nextPm[ns]) {
                    nextPm[ns] = cand;
                    packed = (uint8_t)((packed & ~(3u << (2u * ns)))
                                       | (st << (2u * ns)));
                }
            }
        }

        prevState[k] = packed;
        for (uint8_t st = 0u; st < 4u; st++)
            pm[st] = nextPm[st];
    }

    memset(hdr41, 0, DSTAR_HDR_BYTES);
    uint8_t st = 0u; /* Tail-terminated to state 0 */
    for (int k = 329; k >= 0; k--) {
        uint8_t d = (uint8_t)((st >> 1) & 1u);
        if (k < 328 && d != 0u)
            hdr41[(size_t)k >> 3] |= (uint8_t)(1u << (k & 7));
        st = (uint8_t)((prevState[k] >> (2u * st)) & 3u);
    }
}

/* =========================================================================
 * Full Header Encode / Decode & Slow-Data Scrambler
 * ========================================================================= */

void dstarFec_encodeHeader(const uint8_t hdr41[DSTAR_HDR_BYTES],
                           uint8_t bits660[DSTAR_HDR_BITS])
{
    if (hdr41 == NULL || bits660 == NULL)
        return;

    uint8_t coded[DSTAR_HDR_BITS];
    dstarFec_convEncodeHeader(hdr41, coded);
    dstarFec_interleaveHeader(coded, bits660);
    dstarFec_scrambleHeader(bits660);
}

bool dstarFec_decodeHeader(const int8_t soft660[DSTAR_HDR_BITS],
                           uint8_t hdr41[DSTAR_HDR_BYTES])
{
    if (soft660 == NULL || hdr41 == NULL)
        return false;

    /* Fused PN7 descramble + inverse 24x28/24x27 deinterleave to save 660 B stack */
    int8_t deil[DSTAR_HDR_BITS];
    uint8_t s = 0x7Fu;
    for (size_t wire = 0u; wire < DSTAR_HDR_BITS; wire++) {
        uint8_t pn = (uint8_t)(((s >> 6) ^ (s >> 3)) & 1u);
        s = (uint8_t)(((s << 1) | pn) & 0x7Fu);
        int v = (int)soft660[wire];
        if (pn != 0u) {
            v = -v;
            if (v > 127)
                v = 127;
        }
        size_t row, col;
        if (wire < 336u) {
            row = wire / 28u;
            col = wire % 28u;
        } else {
            size_t rem = wire - 336u;
            row = 12u + rem / 27u;
            col = rem % 27u;
        }
        deil[col * 24u + row] = (int8_t)v;
    }

    dstarFec_viterbiDecodeHeader(deil, hdr41);
    return dstarFec_crc16Check(hdr41, DSTAR_HDR_BYTES);
}

void dstarFec_scrambleSlowData(uint8_t slow3[DSTAR_DV_SLOW_BYTES])
{
    if (slow3 == NULL)
        return;

    slow3[0] ^= dstarSlowScramble[0];
    slow3[1] ^= dstarSlowScramble[1];
    slow3[2] ^= dstarSlowScramble[2];
}
