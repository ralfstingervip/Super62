/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <math.h>
#include <string.h>
#include "protocols/YSF/YsfDemod.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SPS   YSF_DEMOD_SPS
#define TAPS  YSF_DEMOD_TAPS
#define MASK  (YSF_DEMOD_RING - 1u)

/* 40-bit YSF Frame Sync (20 dibits, MSB-first) */
#define SYNC_PATTERN   0xD471C9634DULL
#define SYNC_SYMBOLS   YSF_SYNC_DIBITS

/* Sync thresholds */
#define SEARCH_SCORE    0.85f
#define SEARCH_RESIDUAL 0.50f
#define SEARCH_ERRORS   3
#define PEAK_SAMPLES    15u /* 3 symbols at SPS = 5 */

#define TRACK_SCORE     0.65f
#define TRACK_RESIDUAL  0.95f
#define TRACK_ERRORS    7
#define WINDOW          4u

/* Polarity-safe forward DC-wander tracking (normalized, post-polarity) */
#define DC_ALPHA        0.08f
#define DC_CLAMP        0.60f

/* Soft-decision bit reliability scale: 1/3 of outer level -> 216 */
#define SOFT_SCALE      648.0f

/* Carrier loss timeout in 24 kHz samples (500 ms without a sync) */
#define LOST_SAMPLES    12000u

enum demodState {
    STATE_SEARCH = 0,
    STATE_STREAM = 1,
    STATE_RESYNC = 2
};

static float   firTaps[TAPS];
static float   syncU[SYNC_SYMBOLS];
static float   syncUCentered[SYNC_SYMBOLS];
static uint8_t syncDibit[SYNC_SYMBOLS];
static float   syncMean;
static float   syncVar;
static bool    tablesReady;

static inline float dibitToNormLevel(uint8_t dibit)
{
    static const float levels[4] = {
         1.0f / 3.0f, /* 00 -> +1 */
         1.0f,        /* 01 -> +3 */
        -1.0f / 3.0f, /* 10 -> -1 */
        -1.0f         /* 11 -> -3 */
    };
    return levels[dibit & 3u];
}

static void initTables(void)
{
    if (tablesReady)
        return;

    /*
     * 41-tap C4FM RX filter at 24 kHz:
     * 5-tap boxcar convolved with 37-tap Blackman-windowed sinc LPF
     * at fc = 3600 Hz, normalized to unit DC gain.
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

    float m = 0.0f;
    for (int j = 0; j < SYNC_SYMBOLS; j++) {
        uint8_t d = (uint8_t)((SYNC_PATTERN >> (38 - 2 * j)) & 3ULL);
        syncDibit[j] = d;
        syncU[j] = dibitToNormLevel(d);
        m += syncU[j];
    }
    syncMean = m / (float)SYNC_SYMBOLS;

    float v = 0.0f;
    for (int j = 0; j < SYNC_SYMBOLS; j++) {
        syncUCentered[j] = syncU[j] - syncMean;
        v += syncUCentered[j] * syncUCentered[j];
    }
    syncVar = v;

    tablesReady = true;
}

static inline float at(const struct ysfDemod *d, uint32_t i)
{
    return d->ring[i & MASK];
}

static inline bool after(uint32_t a, uint32_t b)
{
    return (int32_t)(a - b) > 0;
}

static inline float atFrac(const struct ysfDemod *d, uint32_t i, float frac)
{
    float a = at(d, i);
    if (frac >= 0.0f)
        return a + frac * (at(d, i + 1u) - a);
    return a - frac * (at(d, i - 1u) - a);
}

static inline uint8_t bitToSoft(uint8_t bit, float distance)
{
    float r = distance * SOFT_SCALE;
    uint8_t rel;
    if (r <= 0.0f)
        rel = 0u;
    else if (r >= 255.0f)
        rel = 255u;
    else
        rel = (uint8_t)r;

    return bit ? (uint8_t)(128u + (rel >> 1)) : (uint8_t)(127u - (rel >> 1));
}

struct syncFit {
    float score;    /* Signed Pearson correlation: < 0 means inverted */
    float level;    /* Signed outer symbol level */
    float dc;       /* Fitted DC offset in input units */
    float residual; /* RMS misfit / |level| */
    int   errors;   /* Hard dibit mismatches against FS */
};

static struct syncFit fitSync(const struct ysfDemod *d, uint32_t end)
{
    struct syncFit r = { 0.0f, 0.0f, 0.0f, 1.0f, SYNC_SYMBOLS };
    float y[SYNC_SYMBOLS];
    float sy = 0.0f;

    for (int j = 0; j < SYNC_SYMBOLS; j++) {
        y[j] = at(d, end - (uint32_t)((SYNC_SYMBOLS - 1 - j) * SPS));
        sy += y[j];
    }

    float my = sy / (float)SYNC_SYMBOLS;
    float syy = 0.0f;
    float suy = 0.0f;
    for (int j = 0; j < SYNC_SYMBOLS; j++) {
        float dy = y[j] - my;
        syy += dy * dy;
        suy += syncUCentered[j] * dy;
    }

    if (syy <= 1e-3f)
        return r;

    r.score = suy / sqrtf(syy * syncVar);
    r.level = suy / syncVar;
    r.dc    = my - r.level * syncMean;

    float mag = fabsf(r.level);
    if (mag <= 1e-3f)
        return r;

    float inv = (r.score < 0.0f) ? -1.0f : 1.0f;
    float e = 0.0f;
    int errors = 0;
    for (int j = 0; j < SYNC_SYMBOLS; j++) {
        float m = y[j] - (r.dc + r.level * syncU[j]);
        e += m * m;

        float norm = inv * (y[j] - r.dc) / mag;
        uint8_t sign  = (norm < 0.0f) ? 1u : 0u;
        uint8_t outer = (fabsf(norm) > (2.0f / 3.0f)) ? 1u : 0u;
        uint8_t got   = (uint8_t)((sign << 1) | outer);
        if (got != syncDibit[j])
            errors++;
    }

    r.residual = sqrtf(e / (float)SYNC_SYMBOLS) / mag;
    r.errors   = errors;
    return r;
}

static float syncFraction(const struct ysfDemod *d)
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

static void sliceSymbol(struct ysfDemod *d, float raw, uint16_t idx,
                        bool trackDc)
{
    float inv = d->inverted ? -1.0f : 1.0f;
    float y = inv * (raw - d->dc) / d->level - d->dcNorm;

    uint8_t sign  = (y < 0.0f) ? 1u : 0u;
    uint8_t outer = (fabsf(y) > (2.0f / 3.0f)) ? 1u : 0u;
    uint8_t dibit = (uint8_t)((sign << 1) | outer);
    float ideal = (outer ? 1.0f : (1.0f / 3.0f)) * (sign ? -1.0f : 1.0f);
    float err = y - ideal;

    if (trackDc) {
        /* Polarity-safe forward DC-wander update in post-polarity domain */
        d->dcNorm += DC_ALPHA * err;
        if (d->dcNorm > DC_CLAMP)
            d->dcNorm = DC_CLAMP;
        else if (d->dcNorm < -DC_CLAMP)
            d->dcNorm = -DC_CLAMP;
    }

    d->frameErrSq += err * err;
    float lsbDist = fabsf(fabsf(y) - (2.0f / 3.0f));
    d->frame.dibits[idx]             = dibit;
    d->frame.softBits[2u * idx]      = bitToSoft(sign, fabsf(y));
    d->frame.softBits[2u * idx + 1u] = bitToSoft(outer, lsbDist);
}

static void streamSymbols(struct ysfDemod *d)
{
    /*
     * Keep streaming read index at least 2 samples behind writeIdx so
     * atFrac() reading (nextSymAt - 1, nextSymAt, nextSymAt + 1) never
     * touches unwritten samples.
     */
    while (d->state == STATE_STREAM
           && (int32_t)(d->writeIdx - d->nextSymAt) >= 2) {
        float raw = atFrac(d, d->nextSymAt, d->frac);
        sliceSymbol(d, raw, d->symIdx, true);
        d->symIdx++;
        d->nextSymAt += SPS;

        if (d->symIdx >= YSF_FRAME_DIBITS) {
            float rms = sqrtf(d->frameErrSq / (float)YSF_FRAME_DIBITS);
            float pct = rms * 100.0f;
            if (pct < 0.0f)
                pct = 0.0f;
            if (pct > 999.0f)
                pct = 999.0f;
            uint16_t errPct = (uint16_t)(pct + 0.5f);
            if (errPct > 999u)
                errPct = 999u;

            d->symbolError       = errPct;
            d->frame.symbolError = errPct;
            d->frame.inverted    = d->inverted;

            /* Transition before callback so cb may safely call reset() */
            d->expectedSyncAt = d->syncAt + (uint32_t)(YSF_FRAME_DIBITS * SPS);
            d->peakLevel      = 0.0f;
            d->peakScore      = 0.0f;
            d->state          = STATE_RESYNC;

            if (d->cb != NULL)
                d->cb(&d->frame, d->ctx);
            break;
        }
    }
}

static void startFrameFromPeak(struct ysfDemod *d, bool updatePolarity)
{
    d->syncAt    = d->peakAt;
    d->frac      = syncFraction(d);
    d->syncScore = d->peakScore;

    if (updatePolarity || d->level <= 0.0f) {
        d->level = d->peakLevel;
    } else {
        d->level = 0.7f * d->peakLevel + 0.3f * d->level;
    }
    d->dc     = d->peakDc;
    d->dcNorm = 0.0f;

    if (updatePolarity)
        d->inverted = (d->peakScoreSigned < 0.0f);

    d->locked         = true;
    d->lastSyncSample = d->syncAt;
    d->frameErrSq     = 0.0f;

    /* Slice the 20 FS dibits directly from the ring buffer */
    for (uint16_t k = 0; k < SYNC_SYMBOLS; k++) {
        uint32_t pos = d->syncAt
                     - (uint32_t)((SYNC_SYMBOLS - 1u - k) * SPS);
        float raw = atFrac(d, pos, d->frac);
        sliceSymbol(d, raw, k, false);
    }

    d->symIdx    = SYNC_SYMBOLS;
    d->nextSymAt = d->syncAt + SPS;
    d->peakLevel = 0.0f;
    d->peakScore = 0.0f;
    d->candidate = false;
    d->state     = STATE_STREAM;

    streamSymbols(d);
}

static void searchSync(struct ysfDemod *d, uint32_t cur)
{
    if (cur < (uint32_t)((SYNC_SYMBOLS - 1) * SPS + 1))
        return;

    /* Fast pre-screen correlation before full residual/error check */
    float y[SYNC_SYMBOLS];
    float sy = 0.0f;
    for (int j = 0; j < SYNC_SYMBOLS; j++) {
        y[j] = at(d, cur - (uint32_t)((SYNC_SYMBOLS - 1 - j) * SPS));
        sy += y[j];
    }

    float my  = sy / (float)SYNC_SYMBOLS;
    float syy = 0.0f;
    float suy = 0.0f;
    for (int j = 0; j < SYNC_SYMBOLS; j++) {
        float dy = y[j] - my;
        syy += dy * dy;
        suy += syncUCentered[j] * dy;
    }

    if (syy > 1e-3f) {
        float preScore = fabsf(suy) / sqrtf(syy * syncVar);
        if (preScore >= SEARCH_SCORE) {
            struct syncFit fit = fitSync(d, cur);
            float s   = fabsf(fit.score);
            float mag = fabsf(fit.level);
            if (s >= SEARCH_SCORE && fit.residual <= SEARCH_RESIDUAL
                && fit.errors <= SEARCH_ERRORS && mag > 1.0f) {
                if (!d->candidate) {
                    d->candidate    = true;
                    d->candidateEnd = cur + PEAK_SAMPLES;
                    d->peakLevel    = 0.0f;
                }
                if (mag > d->peakLevel) {
                    d->peakAt          = cur;
                    d->peakLevel       = mag;
                    d->peakScore       = s;
                    d->peakScoreSigned = fit.score;
                    d->peakDc          = fit.dc;
                }
            }
        }
    }

    /* Finalize once past candidateEnd AND at least 1 sample past peakAt */
    if (d->candidate && !after(d->candidateEnd, cur) && after(cur, d->peakAt)) {
        startFrameFromPeak(d, true);
        return;
    }

    /* Carrier loss timeout if previously locked */
    if (d->locked && !d->candidate
        && (uint32_t)(cur - d->lastSyncSample) >= LOST_SAMPLES) {
        d->locked      = false;
        d->symbolError = 0u;
    }
}

static void resyncWindow(struct ysfDemod *d, uint32_t cur)
{
    if (after(d->expectedSyncAt - WINDOW, cur))
        return;

    if (!after(cur, d->expectedSyncAt + WINDOW)) {
        struct syncFit fit = fitSync(d, cur);
        float s   = fabsf(fit.score);
        float mag = fabsf(fit.level);
        bool inv  = (fit.score < 0.0f);
        if (inv == d->inverted && s >= TRACK_SCORE
            && fit.residual <= TRACK_RESIDUAL && fit.errors <= TRACK_ERRORS
            && mag > 1.0f && mag > d->peakLevel) {
            d->peakAt          = cur;
            d->peakLevel       = mag;
            d->peakScore       = s;
            d->peakScoreSigned = fit.score;
            d->peakDc          = fit.dc;
        }
        return;
    }

    /* cur == expectedSyncAt + WINDOW + 1: peakAt + 1 is guaranteed in ring */
    if (d->peakLevel > 0.0f) {
        startFrameFromPeak(d, false);
    } else {
        /* Missed expected sync: fall back to wide search */
        d->state     = STATE_SEARCH;
        d->candidate = false;
        d->peakLevel = 0.0f;
        searchSync(d, cur);
    }
}

void ysfDemod_init(struct ysfDemod *d, ysfDemodFrameCb cb, void *ctx)
{
    if (d == NULL)
        return;

    initTables();
    memset(d, 0, sizeof(*d));
    d->cb  = cb;
    d->ctx = ctx;
}

void ysfDemod_reset(struct ysfDemod *d)
{
    if (d == NULL)
        return;

    ysfDemodFrameCb cb = d->cb;
    void *ctx = d->ctx;
    ysfDemod_init(d, cb, ctx);
}

void ysfDemod_feed(struct ysfDemod *d, const int16_t *samples, size_t count)
{
    if (d == NULL || samples == NULL)
        return;

    for (size_t s = 0; s < count; s++) {
        /* 2:1 boxcar decimation: 48 kHz -> 24 kHz */
        d->decimSum += (float)samples[s];
        if (++d->decimPhase < YSF_DEMOD_DECIM)
            continue;
        float v = d->decimSum * (1.0f / (float)YSF_DEMOD_DECIM);
        d->decimSum   = 0.0f;
        d->decimPhase = 0u;

        /* 41-tap FIR with doubled delay line */
        d->in[d->inPos]        = v;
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

bool ysfDemod_locked(const struct ysfDemod *d)
{
    return (d != NULL) ? d->locked : false;
}

uint16_t ysfDemod_symbolError(const struct ysfDemod *d)
{
    return (d != NULL) ? d->symbolError : 0u;
}

bool ysfDemod_inverted(const struct ysfDemod *d)
{
    return (d != NULL) ? d->inverted : false;
}
