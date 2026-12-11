/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * SPDX-FileCopyrightText: Copyright 2010 DSD Author (AMBE interleave schedule)
 *
 * SPDX-License-Identifier: GPL-3.0-or-later AND ISC
 */

#include <string.h>
#include "protocols/YSF/YsfFec.h"

#define GOLAY_POLY             0xC75u
#define YSF_VITERBI_MAX_DIBITS 180u
#define YSF_VITERBI_INF        0x3FFFFFFFu

/* PN9 whitening sequence (x^9 + x^5 + 1, init 0x1C9) */
const uint8_t ysfWhitening[20] = {
    0x93u, 0xD7u, 0x51u, 0x21u, 0x9Cu, 0x2Fu, 0x6Cu, 0xD0u, 0xEFu, 0x0Fu,
    0xF8u, 0x3Du, 0xF1u, 0x73u, 0x20u, 0x94u, 0xEDu, 0x1Eu, 0x7Cu, 0xD8u
};

/*
 * AMBE 3600x2450 interleave schedule (shared by DMR and YSF V/D Mode 1),
 * from DSD's dmr_const.h (ISC): dibit i puts its MSB at [rW[i]][rX[i]]
 * and its LSB at [rY[i]][rZ[i]].
 */
static const uint8_t rW[36] = {
    0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1,
    0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 2,
    0, 2, 0, 2, 0, 2, 0, 2, 0, 2, 0, 2
};
static const uint8_t rX[36] = {
    23, 10, 22, 9, 21, 8, 20, 7, 19, 6, 18, 5,
    17,  4, 16, 3, 15, 2, 14, 1, 13, 0, 12, 10,
    11,  9, 10, 8,  9, 7,  8, 6,  7, 5,  6, 4
};
static const uint8_t rY[36] = {
    0, 2, 0, 2, 0, 2, 0, 2, 0, 3, 0, 3,
    1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3,
    1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3
};
static const uint8_t rZ[36] = {
     5,  3,  4,  2,  3, 1,  2, 0,  1, 13,  0, 12,
    22, 11, 21, 10, 20, 9, 19, 8, 18,  7, 17,  6,
    16,  5, 15,  4, 14, 3, 13, 2, 12,  1, 11,  0
};

/*
 * TIA-102.BABA §7.5 72-dibit IMBE intra-frame deinterleaver LUTs
 * (shared by P25 and YSF Voice FR / VW).
 */
static uint8_t imbeW[72];
static uint8_t imbeX[72];
static uint8_t imbeY[72];
static uint8_t imbeZ[72];
static bool imbeReady;

static uint16_t golayP[12];
static uint16_t golayPT[12];
static bool golayReady;

static inline int popcount32(uint32_t v)
{
    int c = 0;
    while (v != 0u) {
        v &= v - 1u;
        c++;
    }
    return c;
}

static inline struct ysfSoftBit softToMbe(uint8_t sb)
{
    struct ysfSoftBit out;
    if (sb >= 128u) {
        out.bit = 1u;
        out.conf = (uint8_t)(((uint16_t)(sb - 128u) * 255u) / 127u);
    } else {
        out.bit = 0u;
        out.conf = (uint8_t)(((uint16_t)(127u - sb) * 255u) / 127u);
    }
    return out;
}

static void linearToImbe(int lin, uint8_t *vec, uint8_t *bit)
{
    static const uint8_t base[8] = { 0, 23, 46, 69, 92, 107, 122, 137 };
    static const uint8_t len[8]  = { 23, 23, 23, 23, 15, 15, 15, 7 };

    for (int u = 0; u < 8; u++) {
        if (lin < (int)(base[u] + len[u])) {
            *vec = (uint8_t)u;
            *bit = (uint8_t)((len[u] - 1) - (lin - base[u]));
            return;
        }
    }
    *vec = 7u;
    *bit = 0u;
}

static void initImbeTables(void)
{
    if (imbeReady)
        return;

    for (int d = 0; d < 72; d++) {
        int col = d / 3;
        int pair = d % 3;
        int linA = (2 * pair) * 24 + col;
        int linB = (2 * pair + 1) * 24 + col;
        int linMsb = ((col & 1) == 0) ? linA : linB;
        int linLsb = ((col & 1) == 0) ? linB : linA;

        linearToImbe(linMsb, &imbeW[d], &imbeX[d]);
        linearToImbe(linLsb, &imbeY[d], &imbeZ[d]);
    }

    imbeReady = true;
}

/* =========================================================================
 * CRC-16/GSM (CCITT162)
 * ========================================================================= */

uint16_t ysf_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0x0000u;

    if (data == NULL)
        return 0xFFFFu;

    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (int b = 0; b < 8; b++) {
            if ((crc & 0x8000u) != 0u)
                crc = (uint16_t)((crc << 1) ^ 0x1021u);
            else
                crc = (uint16_t)(crc << 1);
        }
    }

    return (uint16_t)(crc ^ 0xFFFFu);
}

bool ysf_crc16Check(const uint8_t *data, size_t lenWithCrc)
{
    if (data == NULL || lenWithCrc < 2u)
        return false;

    uint16_t calc = ysf_crc16(data, lenWithCrc - 2u);
    uint16_t rx = (uint16_t)(((uint16_t)data[lenWithCrc - 2u] << 8)
                             | data[lenWithCrc - 1u]);
    return calc == rx;
}

/* =========================================================================
 * Extended Golay(24, 12, 8)
 * ========================================================================= */

static uint16_t golay24Parity(uint16_t data12)
{
    uint32_t rem = ((uint32_t)(data12 & 0xFFFu)) << 11;

    for (int i = 22; i >= 11; i--) {
        if (((rem >> i) & 1u) != 0u)
            rem ^= (uint32_t)GOLAY_POLY << (i - 11);
    }

    uint32_t cw23 = (((uint32_t)(data12 & 0xFFFu)) << 11) | (rem & 0x7FFu);
    uint32_t evenPar = (uint32_t)(popcount32(cw23) & 1);
    return (uint16_t)(((rem & 0x7FFu) << 1) | evenPar);
}

static void initGolayTables(void)
{
    if (golayReady)
        return;

    for (int i = 0; i < 12; i++)
        golayP[i] = golay24Parity((uint16_t)(1u << i));

    for (int j = 0; j < 12; j++) {
        uint16_t col = 0u;
        for (int i = 0; i < 12; i++) {
            if (((golayP[i] >> j) & 1u) != 0u)
                col |= (uint16_t)(1u << i);
        }
        golayPT[j] = col;
    }

    golayReady = true;
}

uint32_t ysf_golay2412Encode(uint16_t data12)
{
    uint16_t d = data12 & 0xFFFu;
    return ((uint32_t)d << 12) | (uint32_t)golay24Parity(d);
}

bool ysf_golay2412Decode(uint32_t cw24, uint16_t *data12, uint8_t *errors)
{
    initGolayTables();

    uint16_t data = (uint16_t)((cw24 >> 12) & 0xFFFu);
    uint16_t par  = (uint16_t)(cw24 & 0xFFFu);
    uint16_t s1   = (uint16_t)(par ^ golay24Parity(data));
    int w;

    /* 1. All errors in parity (weight <= 3) */
    w = popcount32(s1);
    if (w <= 3) {
        if (data12 != NULL)
            *data12 = data;
        if (errors != NULL)
            *errors = (uint8_t)w;
        return true;
    }

    /* 2. 1 error in data, <= 2 errors in parity */
    for (int i = 0; i < 12; i++) {
        w = popcount32((uint32_t)(s1 ^ golayP[i]));
        if (w <= 2) {
            if (data12 != NULL)
                *data12 = (uint16_t)(data ^ (1u << i));
            if (errors != NULL)
                *errors = (uint8_t)(w + 1);
            return true;
        }
    }

    /* Second syndrome s2 = s1 * P^T */
    uint16_t s2 = 0u;
    for (int j = 0; j < 12; j++) {
        if (((s1 >> j) & 1u) != 0u)
            s2 ^= golayPT[j];
    }

    /* 3. All errors in data (weight <= 3) */
    w = popcount32(s2);
    if (w <= 3) {
        if (data12 != NULL)
            *data12 = (uint16_t)(data ^ s2);
        if (errors != NULL)
            *errors = (uint8_t)w;
        return true;
    }

    /* 4. 1 error in parity, <= 2 errors in data */
    for (int j = 0; j < 12; j++) {
        w = popcount32((uint32_t)(s2 ^ golayPT[j]));
        if (w <= 2) {
            if (data12 != NULL)
                *data12 = (uint16_t)(data ^ s2 ^ golayPT[j]);
            if (errors != NULL)
                *errors = (uint8_t)(w + 1);
            return true;
        }
    }

    return false;
}

/* =========================================================================
 * K=5 Rate-1/2 Convolutional Encoder & Soft-Decision Viterbi Decoder
 * ========================================================================= */

void ysf_convEncode(const uint8_t *inBytes, size_t nBits, uint8_t *outDibits)
{
    if (inBytes == NULL || outDibits == NULL)
        return;

    uint8_t st = 0u; /* (d4 << 3) | (d3 << 2) | (d2 << 1) | d1 */

    for (size_t i = 0; i < nBits; i++) {
        uint8_t d  = (uint8_t)((inBytes[i >> 3] >> (7u - (i & 7u))) & 1u);
        uint8_t d1 = (uint8_t)(st & 1u);
        uint8_t d2 = (uint8_t)((st >> 1) & 1u);
        uint8_t d3 = (uint8_t)((st >> 2) & 1u);
        uint8_t d4 = (uint8_t)((st >> 3) & 1u);

        uint8_t s0 = (uint8_t)(d ^ d3 ^ d4);
        uint8_t s1 = (uint8_t)(d ^ d1 ^ d2 ^ d4);
        outDibits[i] = (uint8_t)((s0 << 1) | s1);

        st = (uint8_t)(((st << 1) | d) & 0x0Fu);
    }
}

void ysf_viterbiDecode(const uint8_t *softBits, size_t nDibits,
                       uint8_t *outBytes)
{
    if (softBits == NULL || outBytes == NULL || nDibits == 0u)
        return;

    if (nDibits > YSF_VITERBI_MAX_DIBITS)
        nDibits = YSF_VITERBI_MAX_DIBITS;

    uint32_t pm[16];
    uint32_t nextPm[16];
    uint16_t tb[YSF_VITERBI_MAX_DIBITS];

    pm[0] = 0u;
    for (int s = 1; s < 16; s++)
        pm[s] = YSF_VITERBI_INF;

    for (size_t t = 0; t < nDibits; t++) {
        uint32_t sb0 = softBits[2u * t];
        uint32_t sb1 = softBits[2u * t + 1u];
        uint16_t dec = 0u;

        for (uint8_t ns = 0; ns < 16u; ns++) {
            uint8_t prev0 = (uint8_t)(ns >> 1);
            uint8_t prev1 = (uint8_t)(prev0 | 8u);
            uint8_t d  = (uint8_t)(ns & 1u);
            uint8_t d1 = (uint8_t)(prev0 & 1u);
            uint8_t d2 = (uint8_t)((prev0 >> 1) & 1u);
            uint8_t d3 = (uint8_t)((prev0 >> 2) & 1u);

            uint8_t s0 = (uint8_t)(d ^ d3);
            uint8_t s1 = (uint8_t)(d ^ d1 ^ d2);

            uint32_t bm0 = (s0 ? (255u - sb0) : sb0)
                         + (s1 ? (255u - sb1) : sb1);
            uint32_t bm1 = 510u - bm0;

            uint32_t m0 = pm[prev0] + bm0;
            uint32_t m1 = pm[prev1] + bm1;

            if (m1 < m0) {
                nextPm[ns] = m1;
                dec |= (uint16_t)(1u << ns);
            } else {
                nextPm[ns] = m0;
            }
        }

        memcpy(pm, nextPm, sizeof(pm));
        tb[t] = dec;
    }

    size_t nBytes = (nDibits + 7u) / 8u;
    memset(outBytes, 0, nBytes);

    /* Trace back from final state 0 */
    uint8_t st = 0u;
    for (size_t k = nDibits; k > 0u; k--) {
        size_t t = k - 1u;
        if ((st & 1u) != 0u)
            outBytes[t >> 3] |= (uint8_t)(0x80u >> (t & 7u));
        uint8_t d4 = (uint8_t)((tb[t] >> st) & 1u);
        st = (uint8_t)((st >> 1) | (d4 << 3));
    }
}

/* =========================================================================
 * FICH & DCH Codecs
 * ========================================================================= */

bool ysf_fichDecode(const uint8_t softBits[200], struct ysfFich *out)
{
    if (softBits == NULL)
        return false;

    uint8_t deint[200];
    for (size_t i = 0; i < 100u; i++) {
        size_t w = 20u * (i % 5u) + (i / 5u);
        deint[2u * i]      = softBits[2u * w];
        deint[2u * i + 1u] = softBits[2u * w + 1u];
    }

    uint8_t decoded[13];
    ysf_viterbiDecode(deint, 100u, decoded);

    uint16_t g[4];
    for (int i = 0; i < 4; i++) {
        uint32_t cw = ((uint32_t)decoded[3 * i] << 16)
                    | ((uint32_t)decoded[3 * i + 1] << 8)
                    |  (uint32_t)decoded[3 * i + 2];
        if (!ysf_golay2412Decode(cw, &g[i], NULL))
            return false;
    }

    uint8_t fich[6];
    fich[0] = (uint8_t)(g[0] >> 4);
    fich[1] = (uint8_t)(((g[0] & 0x0Fu) << 4) | (g[1] >> 8));
    fich[2] = (uint8_t)(g[1] & 0xFFu);
    fich[3] = (uint8_t)(g[2] >> 4);
    fich[4] = (uint8_t)(((g[2] & 0x0Fu) << 4) | (g[3] >> 8));
    fich[5] = (uint8_t)(g[3] & 0xFFu);

    if (!ysf_crc16Check(fich, 6u))
        return false;

    if (out != NULL) {
        out->fi   = (uint8_t)((fich[0] >> 6) & 0x03u);
        out->cs   = (uint8_t)((fich[0] >> 4) & 0x03u);
        out->cm   = (uint8_t)((fich[0] >> 2) & 0x03u);
        out->bn   = (uint8_t)(fich[0] & 0x03u);
        out->bt   = (uint8_t)((fich[1] >> 6) & 0x03u);
        out->fn   = (uint8_t)((fich[1] >> 3) & 0x07u);
        out->ft   = (uint8_t)(fich[1] & 0x07u);
        out->dev  = (uint8_t)((fich[2] >> 6) & 0x01u);
        out->mr   = (uint8_t)((fich[2] >> 3) & 0x07u);
        out->voip = (uint8_t)((fich[2] >> 2) & 0x01u);
        out->dt   = (uint8_t)(fich[2] & 0x03u);
        out->sql  = (uint8_t)((fich[3] >> 7) & 0x01u);
        out->sq   = (uint8_t)(fich[3] & 0x7Fu);
        memcpy(out->raw, fich, 4u);
    }

    return true;
}

void ysf_fichEncode(const struct ysfFich *in, uint8_t outDibits[100])
{
    if (in == NULL || outDibits == NULL)
        return;

    uint8_t fich[6];
    fich[0] = (uint8_t)(((in->fi & 0x03u) << 6)
                      | ((in->cs & 0x03u) << 4)
                      | ((in->cm & 0x03u) << 2)
                      |  (in->bn & 0x03u));
    fich[1] = (uint8_t)(((in->bt & 0x03u) << 6)
                      | ((in->fn & 0x07u) << 3)
                      |  (in->ft & 0x07u));
    fich[2] = (uint8_t)(((in->dev & 0x01u) << 6)
                      | ((in->mr & 0x07u) << 3)
                      | ((in->voip & 0x01u) << 2)
                      |  (in->dt & 0x03u));
    fich[3] = (uint8_t)(((in->sql & 0x01u) << 7)
                      |  (in->sq & 0x7Fu));

    uint16_t crc = ysf_crc16(fich, 4u);
    fich[4] = (uint8_t)(crc >> 8);
    fich[5] = (uint8_t)(crc & 0xFFu);

    uint16_t g[4];
    g[0] = (uint16_t)(((uint16_t)fich[0] << 4) | (fich[1] >> 4));
    g[1] = (uint16_t)(((uint16_t)(fich[1] & 0x0Fu) << 8) | fich[2]);
    g[2] = (uint16_t)(((uint16_t)fich[3] << 4) | (fich[4] >> 4));
    g[3] = (uint16_t)(((uint16_t)(fich[4] & 0x0Fu) << 8) | fich[5]);

    uint8_t golayBytes[13];
    for (int i = 0; i < 4; i++) {
        uint32_t cw = ysf_golay2412Encode(g[i]);
        golayBytes[3 * i]     = (uint8_t)((cw >> 16) & 0xFFu);
        golayBytes[3 * i + 1] = (uint8_t)((cw >> 8) & 0xFFu);
        golayBytes[3 * i + 2] = (uint8_t)(cw & 0xFFu);
    }
    golayBytes[12] = 0u; /* 4 zero flush bits */

    uint8_t convDibits[100];
    ysf_convEncode(golayBytes, 100u, convDibits);

    for (size_t i = 0; i < 100u; i++) {
        size_t w = 20u * (i % 5u) + (i / 5u);
        outDibits[w] = convDibits[i];
    }
}

bool ysf_dchLongDecode(const uint8_t softBits[360], uint8_t out20[20])
{
    if (softBits == NULL || out20 == NULL)
        return false;

    uint8_t deint[360];
    for (size_t i = 0; i < 180u; i++) {
        size_t w = 20u * (i % 9u) + (i / 9u);
        deint[2u * i]      = softBits[2u * w];
        deint[2u * i + 1u] = softBits[2u * w + 1u];
    }

    uint8_t dec[23];
    ysf_viterbiDecode(deint, 180u, dec);

    /* CRC-16/GSM is computed over whitened payload BEFORE de-whitening */
    if (!ysf_crc16Check(dec, 22u))
        return false;

    for (size_t i = 0; i < 20u; i++)
        out20[i] = (uint8_t)(dec[i] ^ ysfWhitening[i]);

    return true;
}

bool ysf_dchShortDecode(const uint8_t softBits[200], uint8_t out10[10])
{
    if (softBits == NULL || out10 == NULL)
        return false;

    uint8_t deint[200];
    for (size_t i = 0; i < 100u; i++) {
        size_t w = 20u * (i % 5u) + (i / 5u);
        deint[2u * i]      = softBits[2u * w];
        deint[2u * i + 1u] = softBits[2u * w + 1u];
    }

    uint8_t dec[13];
    ysf_viterbiDecode(deint, 100u, dec);

    /* CRC-16/GSM is computed over whitened payload BEFORE de-whitening */
    if (!ysf_crc16Check(dec, 12u))
        return false;

    for (size_t i = 0; i < 10u; i++)
        out10[i] = (uint8_t)(dec[i] ^ ysfWhitening[i]);

    return true;
}

/* =========================================================================
 * Voice Channel Unpackers (VD2 / VD1 / VFR)
 * ========================================================================= */

uint8_t ysf_vd2DecodeAmbe(const uint8_t softBits[104], char ambe_d[49])
{
    if (softBits == NULL || ambe_d == NULL)
        return 0u;

    uint8_t s[104];
    for (size_t k = 0; k < 104u; k++) {
        size_t idx = 26u * (k % 4u) + (k / 4u);
        uint8_t pn = (uint8_t)((ysfWhitening[idx >> 3] >> (7u - (idx & 7u)))
                               & 1u);
        s[idx] = pn ? (uint8_t)(255u - softBits[k]) : softBits[k];
    }

    uint8_t errs = 0u;
    for (size_t i = 0; i < 27u; i++) {
        uint32_t s0 = s[3u * i];
        uint32_t s1 = s[3u * i + 1u];
        uint32_t s2 = s[3u * i + 2u];
        uint8_t bit = ((s0 + s1 + s2) >= 383u) ? 1u : 0u;
        ambe_d[i] = (char)bit;

        uint8_t h0 = (s0 >= 128u) ? 1u : 0u;
        uint8_t h1 = (s1 >= 128u) ? 1u : 0u;
        uint8_t h2 = (s2 >= 128u) ? 1u : 0u;
        if (h0 != bit || h1 != bit || h2 != bit)
            errs++;
    }

    for (size_t i = 27u; i < 49u; i++)
        ambe_d[i] = (s[81u + (i - 27u)] >= 128u) ? 1 : 0;

    if (s[103] >= 128u)
        errs++;

    return errs;
}

void ysf_vd1UnpackAmbe(const uint8_t softBits[72],
                       struct ysfSoftBit ambeFr[4][24])
{
    if (softBits == NULL || ambeFr == NULL)
        return;

    memset(ambeFr, 0, sizeof(struct ysfSoftBit) * 4u * 24u);

    for (int i = 0; i < 36; i++) {
        ambeFr[rW[i]][rX[i]] = softToMbe(softBits[2 * i]);
        ambeFr[rY[i]][rZ[i]] = softToMbe(softBits[2 * i + 1]);
    }
}

void ysf_vfrUnpackImbe(const uint8_t softBits[144],
                       struct ysfSoftBit imbeFr[8][23])
{
    if (softBits == NULL || imbeFr == NULL)
        return;

    initImbeTables();
    memset(imbeFr, 0, sizeof(struct ysfSoftBit) * 8u * 23u);

    for (int d = 0; d < 72; d++) {
        imbeFr[imbeW[d]][imbeX[d]] = softToMbe(softBits[2 * d]);
        imbeFr[imbeY[d]][imbeZ[d]] = softToMbe(softBits[2 * d + 1]);
    }
}
