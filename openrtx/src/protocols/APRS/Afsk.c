/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Bell 202 AFSK 1200 modem for APRS: a streaming modulator and a software
 * demodulator for FM radio audio. The demodulator follows the well known
 * Direwolf structure (band-pass, mark/space correlators, per-tone AGC, DPLL,
 * several slicers); the code is written from scratch.
 */

#include <math.h>
#include <string.h>
#include "protocols/APRS/Aprs.h"

#define SAMPLES_PER_BIT (AFSK_SAMPLE_RATE / 1200)
#define MARK_INC        214748365u /* 2^32 * 1200 / 24000 */
#define SPACE_INC       393705335u /* 2^32 * 2200 / 24000 */

/* ---- Modulator ---- */

enum { MOD_PRE, MOD_DATA, MOD_POST, MOD_DONE };

/* sin(i * pi / 128) * 32767, i = 0..64 */
static const int16_t quarterSine[65] = {
    0,     804,   1608,  2410,  3212,  4011,  4808,  5602,  6393,  7179,
    7962,  8739,  9512,  10278, 11039, 11793, 12539, 13279, 14010, 14732,
    15446, 16151, 16846, 17530, 18204, 18868, 19519, 20159, 20787, 21403,
    22005, 22594, 23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790,
    27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956, 30273, 30571,
    30852, 31113, 31356, 31580, 31785, 31971, 32137, 32285, 32412, 32521,
    32609, 32678, 32728, 32757, 32767
};

static int32_t sine256(uint32_t i)
{
    uint32_t r = i & 63u;

    switch ((i >> 6) & 3u) {
        case 0:
            return quarterSine[r];
        case 1:
            return quarterSine[64u - r];
        case 2:
            return -quarterSine[r];
        default:
            return -quarterSine[64u - r];
    }
}

bool afsk_modInit(afsk_mod_t *m, const uint8_t *frame, size_t len,
                  uint16_t preFlags, uint16_t postFlags, int16_t amplitude)
{
    if ((len == 0) || (len > AX25_MAX_FRAME))
        return false;

    uint16_t fcs = ax25_fcs(frame, len);

    memset(m, 0, sizeof(*m));
    memcpy(m->frame, frame, len);
    m->frame[len] = (uint8_t)(fcs & 0xFF);
    m->frame[len + 1] = (uint8_t)(fcs >> 8);
    m->len = (uint16_t)(len + 2);
    /* The opening and closing flags are not optional */
    m->preFlags = (preFlags > 0) ? preFlags : 1;
    m->postFlags = (postFlags > 0) ? postFlags : 1;
    m->amplitude = amplitude;
    m->state = MOD_PRE;

    return true;
}

/* Next bit on the line before NRZI, -1 when the frame is done. */
static int mod_nextBit(afsk_mod_t *m)
{
    for (;;) {
        switch (m->state) {
            case MOD_PRE:
            case MOD_POST: {
                uint32_t n = (m->state == MOD_PRE) ? m->preFlags
                                                   : m->postFlags;
                if (m->bitPos < n * 8u) {
                    uint32_t b = m->bitPos++;
                    return (0x7E >> (b & 7u)) & 1;
                }
                m->bitPos = 0;
                m->ones = 0;
                m->state++;
                break;
            }

            case MOD_DATA:
                /* A zero after five ones, also after the last FCS bit */
                if (m->ones == 5) {
                    m->ones = 0;
                    return 0;
                }
                if (m->bitPos < m->len * 8u) {
                    uint32_t b = m->bitPos++;
                    int bit = (m->frame[b >> 3] >> (b & 7u)) & 1;
                    m->ones = bit ? (uint8_t)(m->ones + 1) : 0;
                    return bit;
                }
                m->bitPos = 0;
                m->state = MOD_POST;
                break;

            default:
                return -1;
        }
    }
}

size_t afsk_modRead(afsk_mod_t *m, int16_t *out, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        if (m->sample == 0) {
            int bit = mod_nextBit(m);
            if (bit < 0)
                break;
            if (bit == 0)
                m->tone ^= 1u; /* NRZI: a zero changes the tone */
        }

        m->phase += m->tone ? SPACE_INC : MARK_INC;
        out[i] = (int16_t)((sine256(m->phase >> 24) * m->amplitude) >> 15);

        if (++m->sample == SAMPLES_PER_BIT)
            m->sample = 0;
    }

    return i;
}

/* ---- Demodulator ---- */

#define BPF_TAPS   45   /* band-pass, ~2 bits long                    */
#define COR_LEN    20   /* mark/space correlators, 1 bit              */
#define N_SLICERS  3
#define AGC_ATTACK 0.5f    /* fast attack, per sample                 */
#define AGC_DECAY  1.6e-4f /* slow decay, ~0.25 s                     */
#define PLL_STEP   ((uint32_t)(0x100000000ull / SAMPLES_PER_BIT))
#define PLL_SEARCH 0.50f /* DPLL nudge on a transition, no data       */
#define PLL_LOCKED 0.74f /* DPLL nudge on a transition, in a frame    */
#define DEDUP_TIME (AFSK_SAMPLE_RATE / 10) /* 100 ms                  */
#define MIN_FRAME  (15 + 2)
#define MAX_FRAME  (AX25_MAX_FRAME + 2)

/*
 * Slicer 0 uses the per-tone AGC output, which removes twist. Slicers 1 and
 * 2 compare raw tone amplitudes with the space tone weighted for a flat and
 * a de-emphasized (space ~6 dB down) channel; they catch frames where the
 * AGC is still settling.
 */
static const float spaceGain[N_SLICERS] = { 1.0f, 1.0f, 2.0f };

typedef struct {
    int32_t  pll;
    uint16_t len;   /* bytes in buf, MAX_FRAME + 1 = overflow */
    uint8_t  level; /* last sliced level (1 = mark)           */
    uint8_t  prev;  /* level at the previous bit sample       */
    uint8_t  pat;   /* last 8 bits, newest in bit 7           */
    uint8_t  acc;
    uint8_t  nbits;
    uint8_t  inFrame;
    uint8_t  buf[MAX_FRAME];
} slicer_t;

typedef struct {
    float    bpfCoef[BPF_TAPS];
    float    corCoef[4][COR_LEN]; /* mark cos/sin, space cos/sin */
    float    bpfHist[2 * BPF_TAPS];
    float    corHist[2 * COR_LEN];
    uint16_t bpfPos;
    uint16_t corPos;
    float    mPeak, mValley, sPeak, sValley;
    uint32_t now;
    uint32_t lastTime;
    uint16_t lastFcs;
    uint8_t  lastValid;
    slicer_t sl[N_SLICERS];
} demod_t;

_Static_assert(sizeof(demod_t) <= sizeof(afsk_demod_t),
               "afsk_demod_t.priv is too small");

void afsk_demodInit(afsk_demod_t *dm)
{
    demod_t *d = (demod_t *)dm->priv;
    const float pi = 3.14159265f;
    const float f1 = 900.0f / AFSK_SAMPLE_RATE;
    const float f2 = 2500.0f / AFSK_SAMPLE_RATE;

    memset(d, 0, sizeof(*d));

    /* Windowed-sinc band-pass, Hamming window, unity gain at 1700 Hz */
    float gain = 0.0f;
    for (int i = 0; i < BPF_TAPS; i++) {
        float t = (float)i - (BPF_TAPS - 1) / 2.0f;
        float h;
        if (t == 0.0f)
            h = 2.0f * (f2 - f1);
        else
            h = (sinf(2.0f * pi * f2 * t) - sinf(2.0f * pi * f1 * t))
              / (pi * t);
        h *= 0.54f - 0.46f * cosf(2.0f * pi * (float)i / (BPF_TAPS - 1));
        d->bpfCoef[i] = h;
        gain += h * cosf(2.0f * pi * (1700.0f / AFSK_SAMPLE_RATE) * t);
    }
    for (int i = 0; i < BPF_TAPS; i++)
        d->bpfCoef[i] /= gain;

    /* Correlators: one bit of each tone, sine window */
    for (int i = 0; i < COR_LEN; i++) {
        float w = sinf(pi * ((float)i + 0.5f) / COR_LEN);
        float pm = 2.0f * pi * 1200.0f * (float)i / AFSK_SAMPLE_RATE;
        float ps = 2.0f * pi * 2200.0f * (float)i / AFSK_SAMPLE_RATE;
        d->corCoef[0][i] = w * cosf(pm);
        d->corCoef[1][i] = w * sinf(pm);
        d->corCoef[2][i] = w * cosf(ps);
        d->corCoef[3][i] = w * sinf(ps);
    }
}

static float agc(float v, float *peak, float *valley)
{
    *peak += (v - *peak) * ((v > *peak) ? AGC_ATTACK : AGC_DECAY);
    *valley += (v - *valley) * ((v < *valley) ? AGC_ATTACK : AGC_DECAY);

    float span = *peak - *valley;
    return (span > 1e-6f) ? (v - *valley) / span : 0.0f;
}

static void hdlc_frameEnd(demod_t *d, slicer_t *s, ax25_frameCb cb, void *ctx)
{
    if ((s->nbits != 7) || (s->len < MIN_FRAME) || (s->len > MAX_FRAME))
        return;

    size_t   n = s->len - 2u;
    uint16_t fcs = ax25_fcs(s->buf, n);
    if (fcs != (uint16_t)(s->buf[n] | (s->buf[n + 1] << 8)))
        return;

    /* Several slicers decode the same frame within a few bits */
    if (d->lastValid && (d->lastFcs == fcs)
        && ((uint32_t)(d->now - d->lastTime) < DEDUP_TIME))
        return;

    d->lastValid = 1;
    d->lastFcs = fcs;
    d->lastTime = d->now;
    cb(s->buf, n, ctx);
}

static void hdlc_bit(demod_t *d, slicer_t *s, uint8_t bit, ax25_frameCb cb,
                     void *ctx)
{
    s->pat = (uint8_t)((s->pat >> 1) | (bit << 7));

    if (s->pat == 0x7E) {
        hdlc_frameEnd(d, s, cb, ctx);
        s->len = 0;
        s->nbits = 0;
        s->inFrame = 1;
        return;
    }

    /* Seven ones: abort or idle */
    if ((s->pat & 0xFE) == 0xFE) {
        s->inFrame = 0;
        return;
    }

    if (!s->inFrame)
        return;

    /* Stuffed zero after five ones */
    if ((s->pat & 0xFC) == 0x7C)
        return;

    s->acc = (uint8_t)((s->acc >> 1) | (bit << 7));
    if (++s->nbits < 8)
        return;

    s->nbits = 0;
    if (s->len < MAX_FRAME)
        s->buf[s->len] = s->acc;
    if (s->len <= MAX_FRAME)
        s->len++;
}

static float fir(const float *coef, const float *hist, int n)
{
    float acc = 0.0f;

    for (int i = 0; i < n; i++)
        acc += coef[i] * hist[i];

    return acc;
}

void afsk_demodProcess(afsk_demod_t *dm, const int16_t *samples, size_t n,
                       ax25_frameCb cb, void *ctx)
{
    demod_t *d = (demod_t *)dm->priv;

    for (size_t i = 0; i < n; i++) {
        float x = (float)samples[i] * (1.0f / 32768.0f);

        /* Band-pass: also removes DC and out of band noise */
        d->bpfHist[d->bpfPos] = x;
        d->bpfHist[d->bpfPos + BPF_TAPS] = x;
        if (++d->bpfPos == BPF_TAPS)
            d->bpfPos = 0;
        x = fir(d->bpfCoef, &d->bpfHist[d->bpfPos], BPF_TAPS);

        /* Mark and space amplitudes over the last bit */
        d->corHist[d->corPos] = x;
        d->corHist[d->corPos + COR_LEN] = x;
        if (++d->corPos == COR_LEN)
            d->corPos = 0;

        const float *h = &d->corHist[d->corPos];
        float mi = fir(d->corCoef[0], h, COR_LEN);
        float mq = fir(d->corCoef[1], h, COR_LEN);
        float si = fir(d->corCoef[2], h, COR_LEN);
        float sq = fir(d->corCoef[3], h, COR_LEN);
        float m = sqrtf(mi * mi + mq * mq);
        float s = sqrtf(si * si + sq * sq);

        /* Per-tone AGC: each tone scaled to 0..1 on its own (twist) */
        float mn = agc(m, &d->mPeak, &d->mValley);
        float sn = agc(s, &d->sPeak, &d->sValley);

        d->now++;

        for (int k = 0; k < N_SLICERS; k++) {
            slicer_t *sl = &d->sl[k];
            float v = (k == 0) ? (mn - sn) : (m - s * spaceGain[k]);
            uint8_t level = (v > 0.0f) ? 1 : 0;

            /* DPLL: pull the bit clock towards the middle of the bit */
            if (level != sl->level) {
                float inertia = sl->inFrame ? PLL_LOCKED : PLL_SEARCH;
                sl->pll = (int32_t)((float)sl->pll * inertia);
                sl->level = level;
            }

            int32_t before = sl->pll;
            sl->pll = (int32_t)((uint32_t)sl->pll + PLL_STEP);
            if ((before < 0) || (sl->pll >= 0))
                continue;

            /* NRZI: no change = 1 */
            hdlc_bit(d, sl, (level == sl->prev) ? 1 : 0, cb, ctx);
            sl->prev = level;
        }
    }
}
