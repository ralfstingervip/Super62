/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "protocols/P25/P25Fec.h"
#include "protocols/P25/P25Link.h"
#include "protocols/P25/P25Tx.h"

#define P25_FRAME_SYNC 0x5575F5FF77FFULL
#define P25_ALGID_CLR  0x80u

/* Status symbol value (TIA-102.BAAA Table 8-2: 10 = Unknown / inbound) */
#define P25_STATUS_INBOUND 0x02u

/*
 * TIA-102.BABA valid unvoiced IMBE silence frame (b0 = 128, u0_d = 0x800,
 * u1..u7 = 0, Golay(23,12) c0 = 0x40063A, PRNG-scrambled c1..c6, §7.5
 * 144-bit interleaved, 18 bytes MSB-first).
 */
static const uint8_t imbeSilenceFrame[18] = {
    0xB6u, 0x64u, 0xACu, 0x6Cu, 0xB7u, 0xC1u, 0x06u, 0x44u, 0x43u,
    0xA7u, 0xF4u, 0x2Cu, 0x03u, 0xCCu, 0x38u, 0x31u, 0x93u, 0xB0u
};

struct wireWriter {
    uint8_t *out;
    size_t pos;
    uint8_t status;
};

static void wirePutDibit(struct wireWriter *w, uint8_t dibit)
{
    w->out[w->pos++] = (uint8_t)(dibit & 3u);
    /* Insert status symbol after every 35 data dibits (wire index 35, 71...) */
    if ((w->pos % 36u) == 35u)
        w->out[w->pos++] = w->status;
}

static void wirePutBits(struct wireWriter *w, uint64_t val, int nBits)
{
    for (int shift = nBits - 2; shift >= 0; shift -= 2)
        wirePutDibit(w, (uint8_t)((val >> shift) & 3ULL));
}

static size_t wireFinish(struct wireWriter *w)
{
    while ((w->pos % 36u) != 0u)
        wirePutDibit(w, 0u);
    return w->pos;
}

static void wirePutHeader(struct wireWriter *w, uint16_t nac, uint8_t duid)
{
    wirePutBits(w, P25_FRAME_SYNC, 48);

    uint16_t data16 = (uint16_t)(((nac & 0x0FFFu) << 4) | (duid & 0x0Fu));
    uint64_t cw63 = p25_bchEncode(data16);
    uint64_t bit63 = (duid == P25_DUID_LDU1 || duid == P25_DUID_LDU2)
                         ? 1ULL
                         : 0ULL;
    uint64_t nid64 = (cw63 << 1) | bit63;
    wirePutBits(w, nid64, 64);
}

static void wirePutImbe(struct wireWriter *w, const uint8_t frame[18])
{
    for (int i = 0; i < 18; i++) {
        uint8_t b = frame[i];
        wirePutDibit(w, (uint8_t)(b >> 6));
        wirePutDibit(w, (uint8_t)(b >> 4));
        wirePutDibit(w, (uint8_t)(b >> 2));
        wirePutDibit(w, b);
    }
}

/* Pack multiples of 3 bytes (MSB-first) into 6-bit GF(64) symbols */
static void bytesToHex(const uint8_t *in, size_t nBytes, uint8_t *hex)
{
    size_t h = 0u;
    for (size_t i = 0u; i + 2u < nBytes; i += 3u) {
        uint8_t b0 = in[i];
        uint8_t b1 = in[i + 1u];
        uint8_t b2 = in[i + 2u];
        hex[h++] = (uint8_t)((b0 >> 2) & 0x3Fu);
        hex[h++] = (uint8_t)(((b0 & 0x03u) << 4) | ((b1 >> 4) & 0x0Fu));
        hex[h++] = (uint8_t)(((b1 & 0x0Fu) << 2) | ((b2 >> 6) & 0x03u));
        hex[h++] = (uint8_t)(b2 & 0x3Fu);
    }
}

static size_t buildLdu(uint8_t *dibits, uint16_t nac, uint8_t duid,
                       const uint8_t rs24[24], const uint8_t imbe[9][18])
{
    struct wireWriter w = { dibits, 0u, P25_STATUS_INBOUND };

    wirePutHeader(&w, nac, duid);
    wirePutImbe(&w, imbe[0]);
    wirePutImbe(&w, imbe[1]);
    for (int g = 0; g < 6; g++) {
        for (int j = 0; j < 4; j++) {
            uint16_t cw10 = p25_hamming10Encode(rs24[g * 4 + j]);
            wirePutBits(&w, cw10, 10);
        }
        wirePutImbe(&w, imbe[g + 2]);
    }
    wirePutBits(&w, p25_cyclic16Encode(0u), 16);
    wirePutBits(&w, p25_cyclic16Encode(0u), 16);
    wirePutImbe(&w, imbe[8]);
    return wireFinish(&w);
}

size_t p25Tx_hdu(uint8_t *dibits, const struct p25TxCall *call)
{
    uint8_t hdu[15];
    uint8_t rs[36];
    struct wireWriter w = { dibits, 0u, P25_STATUS_INBOUND };

    memset(hdu, 0, sizeof(hdu));
    /* MI[0..8] = 0, MFID = 0x00, ALGID = 0x80 (clear), KID = 0x0000 */
    hdu[10] = P25_ALGID_CLR;
    hdu[13] = (uint8_t)(call->tg >> 8);
    hdu[14] = (uint8_t)(call->tg & 0xFFu);

    bytesToHex(hdu, sizeof(hdu), rs);
    p25_rsEncode(rs, 36, 20);

    wirePutHeader(&w, call->nac, P25_DUID_HDU);
    for (int i = 0; i < 36; i++)
        wirePutBits(&w, p25_golay18Encode(rs[i]), 18);

    return wireFinish(&w);
}

size_t p25Tx_ldu1(uint8_t *dibits, const struct p25TxCall *call,
                  const uint8_t imbe[9][18])
{
    uint8_t lc[9];
    uint8_t rs[24];
    uint32_t src = call->src & 0xFFFFFFu;

    /* Group Voice Channel User LCW: LCF=0x00, MFID=0x00, ESO=0x00 */
    lc[0] = 0x00u;
    lc[1] = 0x00u;
    lc[2] = 0x00u;
    lc[3] = 0x00u;
    lc[4] = (uint8_t)(call->tg >> 8);
    lc[5] = (uint8_t)(call->tg & 0xFFu);
    lc[6] = (uint8_t)((src >> 16) & 0xFFu);
    lc[7] = (uint8_t)((src >> 8) & 0xFFu);
    lc[8] = (uint8_t)(src & 0xFFu);

    bytesToHex(lc, sizeof(lc), rs);
    p25_rsEncode(rs, 24, 12);

    return buildLdu(dibits, call->nac, P25_DUID_LDU1, rs, imbe);
}

size_t p25Tx_ldu2(uint8_t *dibits, const struct p25TxCall *call,
                  const uint8_t imbe[9][18])
{
    uint8_t ess[12];
    uint8_t rs[24];

    /* Clear Encryption Sync: MI[0..8] = 0, ALGID = 0x80, KID = 0x0000 */
    memset(ess, 0, sizeof(ess));
    ess[9] = P25_ALGID_CLR;

    bytesToHex(ess, sizeof(ess), rs);
    p25_rsEncode(rs, 24, 16);

    return buildLdu(dibits, call->nac, P25_DUID_LDU2, rs, imbe);
}

size_t p25Tx_tdu(uint8_t *dibits, const struct p25TxCall *call)
{
    struct wireWriter w = { dibits, 0u, P25_STATUS_INBOUND };

    wirePutHeader(&w, call->nac, P25_DUID_TDU);
    return wireFinish(&w);
}

void p25Tx_silence(uint8_t imbe[9][18])
{
    for (int i = 0; i < 9; i++)
        memcpy(imbe[i], imbeSilenceFrame, sizeof(imbeSilenceFrame));
}

/*
 * TIA-102.BAAA C4FM TX pulse-shaping filter at 48 kHz (P25_MOD_SPS = 10):
 * 121-tap Kaiser-windowed (beta = 3.0) Raised Cosine (alpha = 0.2) multiplied
 * by inverse-sinc (pi*f*T / sin(pi*f*T), T = 1/4800 s, |f| <= 2880 Hz).
 */
static const float c4fmPulse[P25_MOD_TAPS] = {
    +0.0009244f, +0.0000043f, -0.0012809f, -0.0028426f, -0.0045192f,
    -0.0060822f, -0.0072552f, -0.0077448f, -0.0072820f, -0.0056683f,
    -0.0028227f, +0.0011785f, +0.0060778f, +0.0114311f, +0.0166307f,
    +0.0209532f, +0.0236352f, +0.0239675f, +0.0214010f, +0.0156499f,
    +0.0067799f, -0.0047352f, -0.0179987f, -0.0317288f, -0.0443511f,
    -0.0541439f, -0.0594248f, -0.0587623f, -0.0511902f, -0.0363981f,
    -0.0148724f, +0.0120368f, +0.0421402f, +0.0725352f, +0.0998310f,
    +0.1204613f, +0.1310579f, +0.1288528f, +0.1120659f, +0.0802356f,
    +0.0344495f, -0.0225598f, -0.0864774f, -0.1516362f, -0.2114073f,
    -0.2587233f, -0.2866941f, -0.2892613f, -0.2618285f, -0.2018047f,
    -0.1090025f, +0.0141563f, +0.1626586f, +0.3291496f, +0.5044042f,
    +0.6779824f, +0.8390182f, +0.9770710f, +1.0829657f, +1.1495440f,
    +1.1722567f, +1.1495440f, +1.0829657f, +0.9770710f, +0.8390182f,
    +0.6779824f, +0.5044042f, +0.3291496f, +0.1626586f, +0.0141563f,
    -0.1090025f, -0.2018047f, -0.2618285f, -0.2892613f, -0.2866941f,
    -0.2587233f, -0.2114073f, -0.1516362f, -0.0864774f, -0.0225598f,
    +0.0344495f, +0.0802356f, +0.1120659f, +0.1288528f, +0.1310579f,
    +0.1204613f, +0.0998310f, +0.0725352f, +0.0421402f, +0.0120368f,
    -0.0148724f, -0.0363981f, -0.0511902f, -0.0587623f, -0.0594248f,
    -0.0541439f, -0.0443511f, -0.0317288f, -0.0179987f, -0.0047352f,
    +0.0067799f, +0.0156499f, +0.0214010f, +0.0239675f, +0.0236352f,
    +0.0209532f, +0.0166307f, +0.0114311f, +0.0060778f, +0.0011785f,
    -0.0028227f, -0.0056683f, -0.0072820f, -0.0077448f, -0.0072552f,
    -0.0060822f, -0.0045192f, -0.0028426f, -0.0012809f, +0.0000043f,
    +0.0009244f
};

void p25Mod_init(struct p25Mod *m, float outer)
{
    memset(m, 0, sizeof(*m));
    float dcSum = 0.0f;
    for (int i = 0; i < P25_MOD_TAPS; i++)
        dcSum += c4fmPulse[i];
    float dcAvg = dcSum / (float)P25_MOD_SPS;
    m->gain = outer / (3.0f * dcAvg);
}

/* Dibit -> 4FSK symbol: 01 -> +3, 00 -> +1, 10 -> -1, 11 -> -3 */
static int8_t dibitToSym(uint8_t d)
{
    static const int8_t map[4] = { 1, 3, -1, -3 };
    return map[d & 3u];
}

void p25Mod_symbols(struct p25Mod *m, const uint8_t *dibits, size_t n,
                    int16_t *out)
{
    int8_t win[13];
    memcpy(win, m->hist, 12);

    for (size_t k = 0u; k < n; k++) {
        win[12] = dibitToSym(dibits[k]);

        for (int phase = 0; phase < P25_MOD_SPS; phase++) {
            float y = 0.0f;
            int idx = 12;
            for (int tap = phase; tap < P25_MOD_TAPS; tap += P25_MOD_SPS)
                y += c4fmPulse[tap] * (float)win[idx--];
            y *= m->gain;
            out[k * P25_MOD_SPS + (size_t)phase] = (int16_t)(
                y > 32767.0f  ? 32767 :
                y < -32768.0f ? -32768 :
                                (int)y);
        }

        memmove(&win[0], &win[1], 12);
    }

    memcpy(m->hist, win, 12);
}
