/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <math.h>
#include <string.h>
#include "protocols/P25/P25Demod.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SPS   P25_DEMOD_SPS
#define TAPS  P25_DEMOD_TAPS
#define MASK  (P25_DEMOD_RING - 1u)

/* 48-bit P25 Frame Sync (24 outer dibits, MSB-first) */
#define SYNC_PATTERN  0x5575F5FF77FFULL
#define SYNC_SYMBOLS  24
#define SYNC_SUM      (-2.0f)
#define SYNC_DEN      23.833333f

/* Sync thresholds */
#define SEARCH_SCORE  0.80f
#define SEARCH_ERRORS 1
#define SEARCH_SPREAD 0.32f
#define PEAK_SAMPLES  40u /* 8 symbols at SPS = 5 */

#define TRACK_SCORE   0.60f
#define TRACK_ERRORS  4
#define TRACK_SPREAD  0.50f
#define WINDOW        4u

/* Forward DC-wander tracking (normalized, post-polarity) */
#define DC_ALPHA      0.08f
#define DC_CLAMP      0.60f

/* Soft-decision bit reliability scale */
#define SOFT_SCALE    648.0f

/* Carrier loss timeout in 24 kHz samples (500 ms without a sync) */
#define LOST_SAMPLES  12000u

enum demodState {
    STATE_SEARCH = 0,
    STATE_STREAM = 1,
    STATE_RESYNC = 2
};

static float firTaps[TAPS];
static int8_t syncSym[SYNC_SYMBOLS];
static bool tablesReady;

static void initTables(void)
{
    if (tablesReady)
        return;

    /*
     * 41-tap C4FM RX filter at 24 kHz:
     * 5-tap boxcar (cancels TX inverse-sinc S(f)) convolved with
     * 37-tap Blackman-windowed sinc LPF at fc = 3600 Hz, normalized
     * to unit DC gain.
     */
    double lpf[37];
    const double fcNorm = 3600.0 / 24000.0;
    for (int k = 0; k < 37; k++) {
        int m = k - 18;
        double h = (m == 0)
                 ? (2.0 * fcNorm)
                 : (sin(2.0 * M_PI * fcNorm * (double)m) / (M_PI * (double)m));
        double w = 0.42
                 - 0.50 * cos(2.0 * M_PI * (double)k / 36.0)
                 + 0.08 * cos(4.0 * M_PI * (double)k / 36.0);
        lpf[k] = h * w;
    }

    double conv[TAPS];
    double sum = 0.0;
    for (int i = 0; i < TAPS; i++) {
        double acc = 0.0;
        for (int b = 0; b < 5; b++) {
            int idx = i - b;
            if (idx >= 0 && idx < 37)
                acc += 0.2 * lpf[idx];
        }
        conv[i] = acc;
        sum += acc;
    }

    for (int i = 0; i < TAPS; i++)
        firTaps[i] = (float)(conv[i] / sum);

    for (int j = 0; j < SYNC_SYMBOLS; j++) {
        int msb = (int)((SYNC_PATTERN >> (47 - 2 * j)) & 1ULL);
        syncSym[j] = msb ? -1 : 1;
    }

    tablesReady = true;
}

static inline float at(const struct p25Demod *d, uint32_t i)
{
    return d->ring[i & MASK];
}

static inline bool after(uint32_t a, uint32_t b)
{
    return (int32_t)(a - b) > 0;
}

static inline float atFrac(const struct p25Demod *d, uint32_t i, float frac)
{
    float a = at(d, i);
    if (frac >= 0.0f)
        return a + frac * (at(d, i + 1u) - a);
    return a - frac * (at(d, i - 1u) - a);
}

static inline uint8_t reliability(float distance)
{
    float r = distance * SOFT_SCALE;
    if (r <= 0.0f)
        return 0u;
    return (r >= 255.0f) ? 255u : (uint8_t)r;
}

struct syncFit {
    float score;  /* Signed correlation: < 0 means inverted polarity */
    float level;  /* Signed outer symbol level */
    float dc;     /* Fitted DC offset in input units */
    int errors;   /* Sync symbols of wrong sign */
    float spread; /* RMS magnitude spread / |level| */
};

static struct syncFit fitSync(const struct p25Demod *d, uint32_t end)
{
    struct syncFit r = { 0.0f, 0.0f, 0.0f, SYNC_SYMBOLS, 1.0f };
    float y[SYNC_SYMBOLS];
    float sy = 0.0f;
    float suy = 0.0f;

    for (int j = 0; j < SYNC_SYMBOLS; j++) {
        y[j] = at(d, end - (uint32_t)((SYNC_SYMBOLS - 1 - j) * SPS));
        sy += y[j];
        suy += (float)syncSym[j] * y[j];
    }

    float mean = sy / (float)SYNC_SYMBOLS;
    float dev = 0.0f;
    for (int j = 0; j < SYNC_SYMBOLS; j++)
        dev += fabsf(y[j] - mean);
    if (dev <= 1e-3f)
        return r;

    r.score = (suy - mean * SYNC_SUM) / dev;
    r.level = (suy - SYNC_SUM * sy / (float)SYNC_SYMBOLS) / SYNC_DEN;
    r.dc = (sy - r.level * SYNC_SUM) / (float)SYNC_SYMBOLS;

    r.errors = 0;
    float spread = 0.0f;
    float mag = fabsf(r.level);
    for (int j = 0; j < SYNC_SYMBOLS; j++) {
        float v = (y[j] - r.dc) * r.level * (float)syncSym[j];
        if (v <= 0.0f)
            r.errors++;
        float e = fabsf(y[j] - r.dc) - mag;
        spread += e * e;
    }
    r.spread = (mag > 0.0f)
             ? (sqrtf(spread / (float)SYNC_SYMBOLS) / mag) : 1.0f;

    return r;
}

static float syncFraction(const struct p25Demod *d)
{
    float cm = fabsf(fitSync(d, d->syncAt - 1u).level);
    float c0 = fabsf(fitSync(d, d->syncAt).level);
    float cp = fabsf(fitSync(d, d->syncAt + 1u).level);
    float den = cm - 2.0f * c0 + cp;
    if (den >= 0.0f)
        return 0.0f;
    float frac = 0.5f * (cm - cp) / den;
    if (frac > 0.5f)
        return 0.5f;
    if (frac < -0.5f)
        return -0.5f;
    return frac;
}

static void streamSymbols(struct p25Demod *d)
{
    /*
     * Ensure streaming read index always trails writeIdx by >= 2 samples
     * so atFrac() reading (nextSymAt - 1, nextSymAt, nextSymAt + 1) never
     * touches unwritten samples.
     */
    while (d->state == STATE_STREAM
           && (int32_t)(d->writeIdx - d->nextSymAt) >= 2) {
        float raw = atFrac(d, d->nextSymAt, d->frac);
        float inv = d->inverted ? -1.0f : 1.0f;
        float y = inv * (raw - d->dc) / d->level - d->dcNorm;

        uint8_t sign = (y < 0.0f) ? 1u : 0u;
        uint8_t outer = (fabsf(y) > (2.0f / 3.0f)) ? 1u : 0u;
        uint8_t dibit = (uint8_t)((sign << 1) | outer);
        float ideal = (outer ? 1.0f : (1.0f / 3.0f))
                    * (sign ? -1.0f : 1.0f);

        /* Polarity-safe forward DC-wander update */
        float err = y - ideal;
        d->dcNorm += DC_ALPHA * err;
        if (d->dcNorm > DC_CLAMP)
            d->dcNorm = DC_CLAMP;
        else if (d->dcNorm < -DC_CLAMP)
            d->dcNorm = -DC_CLAMP;

        /* Running RMS symbol error percentage (0..100%) */
        d->errEma = 0.98f * d->errEma + 0.02f * (err * err);
        float pct = sqrtf(d->errEma) * 100.0f;
        if (pct > 100.0f)
            pct = 100.0f;
        d->symbolError = (uint8_t)(pct + 0.5f);

        uint8_t msbConf = reliability(fabsf(y));
        uint8_t lsbConf = reliability(fabsf(fabsf(y) - (2.0f / 3.0f)));

        d->nextSymAt += SPS;

        enum p25DemodAction act = P25_DEMOD_CONTINUE;
        if (d->onSymbol != NULL)
            act = d->onSymbol(dibit, y, msbConf, lsbConf, d->ctx);

        if (act == P25_DEMOD_FRAME_DONE) {
            d->expectedSyncAt = d->nextSymAt
                              + (uint32_t)((SYNC_SYMBOLS - 1) * SPS);
            d->peakLevel = 0.0f;
            d->peakScore = 0.0f;
            d->state = STATE_RESYNC;
            break;
        } else if (act == P25_DEMOD_ABORT) {
            d->state = STATE_SEARCH;
            d->candidate = false;
            d->peakLevel = 0.0f;
            break;
        }
    }
}

static void startStreamFromPeak(struct p25Demod *d, bool updatePolarity)
{
    d->syncAt = d->peakAt;
    d->frac = syncFraction(d);
    d->syncScore = d->peakScore;
    d->level = d->peakLevel;
    d->dc = d->peakDc;
    d->dcNorm = 0.0f;
    if (updatePolarity)
        d->inverted = (d->peakScoreSigned < 0.0f);
    d->locked = true;
    d->lastSyncSample = d->syncAt;
    d->nextSymAt = d->syncAt + SPS;
    d->peakLevel = 0.0f;
    d->peakScore = 0.0f;
    d->candidate = false;
    d->state = STATE_STREAM;

    if (d->onSync != NULL)
        d->onSync(d->ctx);

    streamSymbols(d);
}

static void searchSync(struct p25Demod *d, uint32_t cur)
{
    if (cur < (uint32_t)((SYNC_SYMBOLS - 1) * SPS + 1))
        return;

    /* Fast pre-screen before full least-squares fit */
    float y[SYNC_SYMBOLS];
    float sy = 0.0f;
    float suy = 0.0f;
    for (int j = 0; j < SYNC_SYMBOLS; j++) {
        y[j] = at(d, cur - (uint32_t)((SYNC_SYMBOLS - 1 - j) * SPS));
        sy += y[j];
        suy += (float)syncSym[j] * y[j];
    }

    float mean = sy / (float)SYNC_SYMBOLS;
    float dev = 0.0f;
    for (int j = 0; j < SYNC_SYMBOLS; j++)
        dev += fabsf(y[j] - mean);

    if (dev > 1e-3f) {
        float preScore = fabsf((suy - mean * SYNC_SUM) / dev);
        if (preScore >= SEARCH_SCORE) {
            struct syncFit fit = fitSync(d, cur);
            float s = fabsf(fit.score);
            float mag = fabsf(fit.level);
            if (s >= SEARCH_SCORE && fit.errors <= SEARCH_ERRORS
                && fit.spread <= SEARCH_SPREAD && mag > 1.0f) {
                if (!d->candidate) {
                    d->candidate = true;
                    d->candidateEnd = cur + PEAK_SAMPLES;
                    d->peakLevel = 0.0f;
                }
                if (mag > d->peakLevel) {
                    d->peakAt = cur;
                    d->peakLevel = mag;
                    d->peakScore = s;
                    d->peakScoreSigned = fit.score;
                    d->peakDc = fit.dc;
                }
            }
        }
    }

    /* Finalize once past candidateEnd AND at least 1 sample past peakAt */
    if (d->candidate && !after(d->candidateEnd, cur) && after(cur, d->peakAt)) {
        startStreamFromPeak(d, true);
        return;
    }

    /* Check carrier loss timeout if previously locked */
    if (d->locked && !d->candidate
        && (uint32_t)(cur - d->lastSyncSample) >= LOST_SAMPLES) {
        d->locked = false;
        d->symbolError = 0u;
        d->errEma = 0.0f;
        if (d->onLost != NULL)
            d->onLost(d->ctx);
    }
}

static void resyncWindow(struct p25Demod *d, uint32_t cur)
{
    if (after(d->expectedSyncAt - WINDOW, cur))
        return;

    if (!after(cur, d->expectedSyncAt + WINDOW)) {
        struct syncFit fit = fitSync(d, cur);
        float s = fabsf(fit.score);
        float mag = fabsf(fit.level);
        bool inv = (fit.score < 0.0f);
        if (inv == d->inverted && s >= TRACK_SCORE
            && fit.errors <= TRACK_ERRORS && fit.spread <= TRACK_SPREAD
            && mag > 1.0f && mag > d->peakLevel) {
            d->peakAt = cur;
            d->peakLevel = mag;
            d->peakScore = s;
            d->peakScoreSigned = fit.score;
            d->peakDc = fit.dc;
        }
        return;
    }

    /* cur == expectedSyncAt + WINDOW + 1: peakAt + 1 is guaranteed in ring */
    if (d->peakLevel > 0.0f) {
        startStreamFromPeak(d, false);
    } else {
        /* Missed expected sync: fall back to wide search */
        d->state = STATE_SEARCH;
        d->candidate = false;
        d->peakLevel = 0.0f;
        searchSync(d, cur);
    }
}

void p25Demod_init(struct p25Demod *d, p25DemodSyncFn onSync,
                   p25DemodSymbolFn onSymbol, p25DemodLostFn onLost,
                   void *ctx)
{
    initTables();
    memset(d, 0, sizeof(*d));
    d->onSync = onSync;
    d->onSymbol = onSymbol;
    d->onLost = onLost;
    d->ctx = ctx;
}

void p25Demod_reset(struct p25Demod *d)
{
    p25DemodSyncFn onSync = d->onSync;
    p25DemodSymbolFn onSymbol = d->onSymbol;
    p25DemodLostFn onLost = d->onLost;
    void *ctx = d->ctx;

    p25Demod_init(d, onSync, onSymbol, onLost, ctx);
}

void p25Demod_process(struct p25Demod *d, const int16_t *samples,
                      size_t count)
{
    for (size_t s = 0; s < count; s++) {
        /* 2:1 boxcar decimation: 48 kHz -> 24 kHz */
        d->decimSum += (float)samples[s];
        if (++d->decimPhase < P25_DEMOD_DECIM)
            continue;
        float v = d->decimSum * (1.0f / (float)P25_DEMOD_DECIM);
        d->decimSum = 0.0f;
        d->decimPhase = 0u;

        /* 41-tap FIR with doubled delay line */
        d->in[d->inPos] = v;
        d->in[d->inPos + TAPS] = v;
        d->inPos = (d->inPos + 1u) % TAPS;
        const float *x = &d->in[d->inPos];
        float y = 0.0f;
        for (int i = 0; i < TAPS; i++)
            y += firTaps[i] * x[i];

        uint32_t cur = d->writeIdx++;
        d->ring[cur & MASK] = y;

        switch (d->state) {
            case STATE_SEARCH:
                searchSync(d, cur);
                break;
            case STATE_STREAM:
                streamSymbols(d);
                break;
            case STATE_RESYNC:
                resyncWindow(d, cur);
                break;
            default:
                d->state = STATE_SEARCH;
                break;
        }
    }
}

bool p25Demod_locked(const struct p25Demod *d)
{
    return d->locked;
}
