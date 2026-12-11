/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <math.h>
#include <string.h>
#include "protocols/YSF/YsfFec.h"
#include "protocols/YSF/YsfTx.h"

/* 40-bit YSF Frame Sync (20 dibits, MSB-first) */
#define YSF_TX_FS_PATTERN 0xD471C9634DULL

#define PI_F  3.14159265f
#define ALPHA 0.2f

/* =========================================================================
 * Setting & Field Helpers
 * ========================================================================= */

uint8_t ysfTx_dgId(uint8_t setting)
{
    return (setting <= 99u) ? setting : 0u;
}

void ysfTx_callsign(const char *setting, char out[10])
{
    if (out == NULL)
        return;

    memset(out, ' ', 10u);
    bool hasChar = false;

    if (setting != NULL) {
        for (size_t i = 0; i < 10u && setting[i] != '\0'; i++) {
            unsigned char c = (unsigned char)setting[i];
            if (c >= 'a' && c <= 'z')
                c = (unsigned char)(c - 'a' + 'A');
            if (c >= 0x20u && c <= 0x7Eu) {
                out[i] = (char)c;
                if (c != ' ')
                    hasChar = true;
            }
        }
    }

    if (!hasChar)
        memcpy(out, "N0CALL    ", 10u);
}

void ysfTx_radioId(const char *setting, char out[5])
{
    if (out == NULL)
        return;

    memset(out, ' ', 5u);
    bool hasChar = false;

    if (setting != NULL) {
        size_t o = 0u;
        for (size_t i = 0; i < 6u && o < 5u && setting[i] != '\0'; i++) {
            unsigned char c = (unsigned char)setting[i];
            if (c >= 'a' && c <= 'z')
                c = (unsigned char)(c - 'a' + 'A');
            if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
                out[o++] = (char)c;
                hasChar = true;
            }
        }
    }

    if (!hasChar)
        memcpy(out, "00001", 5u);
}

/* =========================================================================
 * Internal FEC & Framing Helpers
 * ========================================================================= */

static void copyAsciiField(uint8_t *dst, const char *src, size_t n)
{
    memset(dst, ' ', n);
    if (src == NULL)
        return;

    for (size_t i = 0; i < n && src[i] != '\0'; i++) {
        unsigned char c = (unsigned char)src[i];
        dst[i] = (c >= 0x20u && c <= 0x7Eu) ? c : (uint8_t)' ';
    }
}

static void putDibits(uint8_t *bits, const uint8_t *dibits, size_t nDibits)
{
    for (size_t i = 0; i < nDibits; i++) {
        bits[2u * i]      = (uint8_t)((dibits[i] >> 1) & 1u);
        bits[2u * i + 1u] = (uint8_t)(dibits[i] & 1u);
    }
}

static void writeFsAndFich(uint8_t bits[960], const struct ysfFich *fich)
{
    for (size_t i = 0; i < 40u; i++)
        bits[i] = (uint8_t)((YSF_TX_FS_PATTERN >> (39u - i)) & 1ULL);

    uint8_t fichDibits[100];
    ysf_fichEncode(fich, fichDibits);
    putDibits(&bits[40u], fichDibits, 100u);
}

/* Encode 20-byte Long DCH: PN9 whiten -> CRC-16/GSM -> K=5 conv -> 20x9 */
static void encodeLongDch(const uint8_t plain20[20], uint8_t wire180[180])
{
    uint8_t buf[23];
    for (size_t i = 0; i < 20u; i++)
        buf[i] = (uint8_t)(plain20[i] ^ ysfWhitening[i]);

    uint16_t crc = ysf_crc16(buf, 20u);
    buf[20] = (uint8_t)(crc >> 8);
    buf[21] = (uint8_t)(crc & 0xFFu);
    buf[22] = 0u; /* 4 zero flush bits */

    uint8_t conv[180];
    ysf_convEncode(buf, 180u, conv);

    for (size_t i = 0; i < 180u; i++) {
        size_t w = 20u * (i % 9u) + (i / 9u);
        wire180[w] = conv[i];
    }
}

/* Encode 10-byte Short DCH: PN9 whiten -> CRC-16/GSM -> K=5 conv -> 20x5 */
static void encodeShortDch(const uint8_t plain10[10], uint8_t wire100[100])
{
    uint8_t buf[13];
    for (size_t i = 0; i < 10u; i++)
        buf[i] = (uint8_t)(plain10[i] ^ ysfWhitening[i]);

    uint16_t crc = ysf_crc16(buf, 10u);
    buf[10] = (uint8_t)(crc >> 8);
    buf[11] = (uint8_t)(crc & 0xFFu);
    buf[12] = 0u; /* 4 zero flush bits */

    uint8_t conv[100];
    ysf_convEncode(buf, 100u, conv);

    for (size_t i = 0; i < 100u; i++) {
        size_t w = 20u * (i % 5u) + (i / 5u);
        wire100[w] = conv[i];
    }
}

/* Encode 49-bit AMBE+2 VD2 payload -> tribit repeat -> PN9 -> 26x4 */
static void encodeVd2Vch(const char ambe[49], uint8_t wireBits[104])
{
    uint8_t raw[104];
    for (size_t i = 0; i < 27u; i++) {
        uint8_t b = (uint8_t)(ambe[i] & 1);
        raw[3u * i]      = b;
        raw[3u * i + 1u] = b;
        raw[3u * i + 2u] = b;
    }
    for (size_t i = 27u; i < 49u; i++)
        raw[81u + (i - 27u)] = (uint8_t)(ambe[i] & 1);
    raw[103] = 0u;

    for (size_t k = 0; k < 104u; k++) {
        size_t idx = 26u * (k % 4u) + (k / 4u);
        uint8_t pn = (uint8_t)((ysfWhitening[idx >> 3] >> (7u - (idx & 7u)))
                               & 1u);
        wireBits[k] = (uint8_t)(raw[idx] ^ pn);
    }
}

static void buildHeaderOrTerm(uint8_t bits[960], const struct ysfTxCall *call,
                              uint8_t fi)
{
    if (bits == NULL || call == NULL)
        return;

    uint8_t dgId = ysfTx_dgId(call->dgId);

    struct ysfFich fich;
    memset(&fich, 0, sizeof(fich));
    fich.fi   = fi;
    fich.cs   = 2u;
    fich.cm   = YSF_CM_GROUP;
    fich.bn   = 0u;
    fich.bt   = 0u;
    fich.fn   = 0u;
    fich.ft   = 5u;
    fich.dev  = 0u;
    fich.mr   = 0u;
    fich.voip = 0u;
    fich.dt   = YSF_DT_VD2;
    fich.sql  = 0u;
    fich.sq   = dgId;

    writeFsAndFich(bits, &fich);

    uint8_t csd1[20];
    uint8_t csd2[20];
    copyAsciiField(csd1, call->dst, 10u);
    copyAsciiField(csd1 + 10u, call->src, 10u);
    copyAsciiField(csd2, call->down, 10u);
    copyAsciiField(csd2 + 10u, call->up, 10u);

    uint8_t dch1[180];
    uint8_t dch2[180];
    encodeLongDch(csd1, dch1);
    encodeLongDch(csd2, dch2);

    /* 5 blocks x (36 dibits CSD1 + 36 dibits CSD2) */
    for (size_t b = 0; b < 5u; b++) {
        size_t bitOff = 240u + b * 144u;
        putDibits(&bits[bitOff], dch1 + b * 36u, 36u);
        putDibits(&bits[bitOff + 72u], dch2 + b * 36u, 36u);
    }
}

/* =========================================================================
 * Public Frame Builders
 * ========================================================================= */

void ysfTx_headerFrame(uint8_t bits[960], const struct ysfTxCall *call)
{
    buildHeaderOrTerm(bits, call, YSF_FI_HEADER);
}

void ysfTx_termFrame(uint8_t bits[960], const struct ysfTxCall *call)
{
    buildHeaderOrTerm(bits, call, YSF_FI_TERM);
}

void ysfTx_dnFrame(uint8_t bits[960], const struct ysfTxCall *call,
                   uint8_t fn, const char ambe[5][49])
{
    if (bits == NULL || call == NULL || ambe == NULL)
        return;

    uint8_t dgId = ysfTx_dgId(call->dgId);
    uint8_t fnMod = (uint8_t)(fn % 6u);

    struct ysfFich fich;
    memset(&fich, 0, sizeof(fich));
    fich.fi   = YSF_FI_COMM;
    fich.cs   = 2u;
    fich.cm   = YSF_CM_GROUP;
    fich.bn   = 0u;
    fich.bt   = 0u;
    fich.fn   = fnMod;
    fich.ft   = 5u;
    fich.dev  = 0u;
    fich.mr   = 0u;
    fich.voip = 0u;
    fich.dt   = YSF_DT_VD2;
    fich.sql  = 0u;
    fich.sq   = dgId;

    writeFsAndFich(bits, &fich);

    uint8_t plain10[10];
    switch (fnMod) {
        case 0u:
            copyAsciiField(plain10, call->dst, 10u);
            break;
        case 1u:
            copyAsciiField(plain10, call->src, 10u);
            break;
        case 2u:
            copyAsciiField(plain10, call->down, 10u);
            break;
        case 3u:
            copyAsciiField(plain10, call->up, 10u);
            break;
        case 4u:
            memset(plain10, ' ', 10u); /* Rem1 + Rem2 */
            break;
        case 5u:
        default:
            memset(plain10, ' ', 5u); /* Rem3 */
            copyAsciiField(plain10 + 5u, call->radioId, 5u); /* Rem4 */
            break;
    }

    uint8_t dch100[100];
    encodeShortDch(plain10, dch100);

    /* 5 blocks x (20 dibits Short DCH + 104 bits VD2 AMBE+2) */
    for (size_t b = 0; b < 5u; b++) {
        size_t bitOff = 240u + b * 144u;
        putDibits(&bits[bitOff], dch100 + b * 20u, 20u);
        encodeVd2Vch(ambe[b], &bits[bitOff + 40u]);
    }
}

void ysfTx_silence(char ambe[5][49])
{
    if (ambe == NULL)
        return;

    /* AMBE+2 2450 valid silence frame: b0 = 124 (0b1111100) in bit indices
     * (0, 1, 2, 3, 37, 38, 39) -> bits 0, 1, 2, 3, 37 set to 1, rest 0 */
    memset(ambe, 0, sizeof(char) * 5u * 49u);
    for (size_t f = 0; f < 5u; f++) {
        ambe[f][0]  = 1;
        ambe[f][1]  = 1;
        ambe[f][2]  = 1;
        ambe[f][3]  = 1;
        ambe[f][37] = 1;
    }
}

/* =========================================================================
 * C4FM 4FSK Root-Raised-Cosine (alpha = 0.2) Modulator
 * ========================================================================= */

static float rrc(float t)
{
    const float a = ALPHA;
    if (fabsf(t) < 1e-6f)
        return 1.0f - a + 4.0f * a / PI_F;
    if (fabsf(fabsf(t) - 1.0f / (4.0f * a)) < 1e-6f) {
        return a / sqrtf(2.0f)
             * ((1.0f + 2.0f / PI_F) * sinf(PI_F / (4.0f * a))
                + (1.0f - 2.0f / PI_F) * cosf(PI_F / (4.0f * a)));
    }
    return (sinf(PI_F * t * (1.0f - a))
            + 4.0f * a * t * cosf(PI_F * t * (1.0f + a)))
         / (PI_F * t * (1.0f - (4.0f * a * t) * (4.0f * a * t)));
}

void ysfMod_init(struct ysfMod *m, float outer)
{
    if (m == NULL)
        return;

    memset(m, 0, sizeof(*m));
    /* A sustained symbol s gives s times the sum of every 10th tap */
    float dc = 0.0f;
    for (int i = 0; i < YSF_MOD_TAPS; i++) {
        m->h[i] = rrc((float)(i - YSF_MOD_TAPS / 2) / (float)YSF_MOD_SPS);
        if (i % YSF_MOD_SPS == 0)
            dc += m->h[i];
    }
    m->gain = outer / (3.0f * dc);
}

/* Dibit to 4FSK symbol: 01 -> +3, 00 -> +1, 10 -> -1, 11 -> -3 */
static int8_t symbol(uint8_t hi, uint8_t lo)
{
    int8_t v = lo ? 3 : 1;
    return hi ? (int8_t)-v : v;
}

void ysfMod_half(struct ysfMod *m, const uint8_t *bits480, int16_t *out2400)
{
    if (m == NULL || bits480 == NULL || out2400 == NULL)
        return;

    int8_t s[8 + YSF_MOD_HALF_DIBITS];

    memcpy(s, m->hist, 8u);
    for (int k = 0; k < YSF_MOD_HALF_DIBITS; k++)
        s[8 + k] = symbol(bits480[2 * k] & 1u, bits480[2 * k + 1] & 1u);
    memcpy(m->hist, &s[YSF_MOD_HALF_DIBITS], 8u);

    /*
     * Symbols as impulses every 10 samples through the 81-tap RRC filter:
     * output sample n corresponds to index n + 80, reached by up to 9 symbols.
     */
    for (int n = 0; n < YSF_MOD_HALF_SAMPLES; n++) {
        int x = n + YSF_MOD_TAPS - 1;
        float y = 0.0f;
        for (int i = x % YSF_MOD_SPS; i < YSF_MOD_TAPS; i += YSF_MOD_SPS)
            y += m->h[i] * (float)s[(x - i) / YSF_MOD_SPS];
        y *= m->gain;
        out2400[n] = (int16_t)(y > 32767.0f  ? 32767 :
                               y < -32768.0f ? -32768 :
                                               (int)y);
    }
}
