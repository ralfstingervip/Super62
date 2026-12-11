/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <math.h>
#include <string.h>
#include "protocols/DSTAR/DstarDemod.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SPS             DSTAR_DEMOD_SPS
#define TAPS            DSTAR_DEMOD_TAPS
#define MASK            (DSTAR_DEMOD_RING - 1u)
#define SYNC_BITS       24

/* Search sync thresholds */
#define SEARCH_SCORE    0.85f
#define SEARCH_RESIDUAL 0.55f
#define SEARCH_ERRORS   2
#define PEAK_SAMPLES    15u /* 3 bits at SPS = 5 */

/* Locked superframe resync thresholds */
#define TRACK_SCORE     0.65f
#define TRACK_RESIDUAL  0.90f
#define TRACK_ERRORS    4
#define RESYNC_WINDOW   2

/* Continuous polarity-safe DC tracker & Gardner TED gain */
#define DC_ALPHA        0.04f
#define DC_CLAMP        0.60f
#define TED_GAIN        0.025f

/* Soft-decision bit scaling: ideal +-1.0 -> +-96 */
#define SOFT_SCALE      96.0f

enum demodState {
    STATE_SEARCH = 0,
    STATE_HEADER = 1,
    STATE_VOICE  = 2
};

enum syncType {
    SYNC_NONE   = 0,
    SYNC_HEADER = 1,
    SYNC_DATA   = 2
};

struct syncTemplate {
    float   u[SYNC_BITS];
    float   uCentered[SYNC_BITS];
    uint8_t bits[SYNC_BITS];
    float   mean;
    float   var;
};

static float               firTaps[TAPS];
static struct syncTemplate hdrSyncTpl;
static struct syncTemplate dataSyncTpl;
static bool                tablesReady;

static void buildSyncTemplate(uint32_t pattern24, struct syncTemplate *tpl)
{
    float m = 0.0f;
    for (int j = 0; j < SYNC_BITS; j++) {
        uint8_t b = (uint8_t)((pattern24 >> (SYNC_BITS - 1 - j)) & 1u);
        tpl->bits[j] = b;
        tpl->u[j]    = b ? 1.0f : -1.0f;
        m += tpl->u[j];
    }
    tpl->mean = m / (float)SYNC_BITS;

    float v = 0.0f;
    for (int j = 0; j < SYNC_BITS; j++) {
        tpl->uCentered[j] = tpl->u[j] - tpl->mean;
        v += tpl->uCentered[j] * tpl->uCentered[j];
    }
    tpl->var = v;
}

static void initTables(void)
{
    if (tablesReady)
        return;

    /*
     * 21-tap Blackman-windowed sinc LPF at 24 kHz, fc = 2800 Hz
     * (-3 dB around ~2400 Hz, smooth passband, unit DC gain).
     */
    const double fcNorm = 2800.0 / 24000.0;
    const int half = (int)(TAPS / 2u);
    double sum = 0.0;
    double tmp[TAPS];

    for (int k = 0; k < (int)TAPS; k++) {
        int m = k - half;
        double h = (m == 0)
                 ? (2.0 * fcNorm)
                 : (sin(2.0 * M_PI * fcNorm * (double)m) / (M_PI * (double)m));
        double w = 0.42
                 - 0.50 * cos(2.0 * M_PI * (double)k / (double)(TAPS - 1u))
                 + 0.08 * cos(4.0 * M_PI * (double)k / (double)(TAPS - 1u));
        tmp[k] = h * w;
        sum += tmp[k];
    }
    for (int k = 0; k < (int)TAPS; k++)
        firTaps[k] = (float)(tmp[k] / sum);

    buildSyncTemplate(DSTAR_FRAME_SYNC_24, &hdrSyncTpl);
    buildSyncTemplate(DSTAR_DATA_SYNC_24, &dataSyncTpl);

    tablesReady = true;
}

static inline float at(const struct dstarDemod *d, uint32_t i)
{
    return d->ring[i & MASK];
}

static inline bool after(uint32_t a, uint32_t b)
{
    return (int32_t)(a - b) > 0;
}

static inline float atFrac(const struct dstarDemod *d, uint32_t i, float frac)
{
    while (frac >= 1.0f) {
        i++;
        frac -= 1.0f;
    }
    while (frac < 0.0f) {
        i--;
        frac += 1.0f;
    }
    float a = at(d, i);
    return a + frac * (at(d, i + 1u) - a);
}

static inline int popcount8(uint8_t v)
{
    int c = 0;
    while (v != 0u) {
        v = (uint8_t)(v & (v - 1u));
        c++;
    }
    return c;
}

static inline int popcount64(uint64_t v)
{
    int c = 0;
    while (v != 0ULL) {
        v &= (v - 1ULL);
        c++;
    }
    return c;
}

static inline int8_t toSoftBit(float y)
{
    float v = y * SOFT_SCALE;
    if (v >= 127.0f)
        return 127;
    if (v <= -127.0f)
        return -127;
    return (int8_t)((v >= 0.0f) ? (v + 0.5f) : (v - 0.5f));
}

static inline uint16_t errSqToPct(float errSq, unsigned n)
{
    if (n == 0u)
        return 0u;
    float rms = sqrtf(errSq / (float)n);
    float pct = rms * 100.0f;
    if (pct < 0.0f)
        pct = 0.0f;
    if (pct > 999.0f)
        pct = 999.0f;
    uint16_t out = (uint16_t)(pct + 0.5f);
    return (out > 999u) ? 999u : out;
}

struct syncFit {
    float score;    /* Signed Pearson correlation (< 0 means inverted) */
    float level;    /* Signed bit level */
    float dc;       /* Fitted DC offset */
    float residual; /* RMS misfit / |level| */
    int   errors;   /* Hard bit mismatches against template */
};

static struct syncFit fitSync(const struct dstarDemod *d,
                              const struct syncTemplate *tpl, uint32_t end)
{
    struct syncFit r = { 0.0f, 0.0f, 0.0f, 1.0f, SYNC_BITS };
    float y[SYNC_BITS];
    float sy = 0.0f;

    for (int j = 0; j < SYNC_BITS; j++) {
        y[j] = at(d, end - (uint32_t)((SYNC_BITS - 1 - j) * (int)SPS));
        sy += y[j];
    }

    float my = sy / (float)SYNC_BITS;
    float syy = 0.0f;
    float suy = 0.0f;
    for (int j = 0; j < SYNC_BITS; j++) {
        float dy = y[j] - my;
        syy += dy * dy;
        suy += tpl->uCentered[j] * dy;
    }

    if (syy <= 1e-3f)
        return r;

    r.score = suy / sqrtf(syy * tpl->var);
    r.level = suy / tpl->var;
    r.dc    = my - r.level * tpl->mean;

    float mag = fabsf(r.level);
    if (mag <= 1e-3f)
        return r;

    float inv = (r.score < 0.0f) ? -1.0f : 1.0f;
    float e = 0.0f;
    int errors = 0;
    for (int j = 0; j < SYNC_BITS; j++) {
        float m = y[j] - (r.dc + r.level * tpl->u[j]);
        e += m * m;

        float norm = inv * (y[j] - r.dc) / mag;
        uint8_t got = (norm >= 0.0f) ? 1u : 0u;
        if (got != tpl->bits[j])
            errors++;
    }

    r.residual = sqrtf(e / (float)SYNC_BITS) / mag;
    r.errors   = errors;
    return r;
}

static float syncFraction(const struct dstarDemod *d,
                          const struct syncTemplate *tpl, uint32_t peakAt)
{
    float cm = fabsf(fitSync(d, tpl, peakAt - 1u).level);
    float c0 = fabsf(fitSync(d, tpl, peakAt).level);
    float cp = fabsf(fitSync(d, tpl, peakAt + 1u).level);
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

static float sliceBit(struct dstarDemod *d, uint32_t symPos, float symFrac,
                      bool track)
{
    float raw = atFrac(d, symPos, symFrac);
    float inv = d->inverted ? -1.0f : 1.0f;
    float y   = inv * (raw - d->dc) / d->level - d->dcNorm;
    float ideal = (y >= 0.0f) ? 1.0f : -1.0f;
    float err   = y - ideal;

    d->frameErrSq += err * err;

    if (track) {
        /* Polarity-safe forward DC wander tracker */
        d->dcNorm += DC_ALPHA * err;
        if (d->dcNorm > DC_CLAMP)
            d->dcNorm = DC_CLAMP;
        else if (d->dcNorm < -DC_CLAMP)
            d->dcNorm = -DC_CLAMP;

        /* Gardner timing error detector on bit transitions */
        if (d->havePrevY && ((y >= 0.0f) != (d->prevY >= 0.0f))) {
            float midRaw = atFrac(d, d->prevSymPos + 2u, d->prevFrac + 0.5f);
            float mid = inv * (midRaw - d->dc) / d->level - d->dcNorm;
            if (mid > 1.0f)
                mid = 1.0f;
            else if (mid < -1.0f)
                mid = -1.0f;
            float ted = ((y >= 0.0f) ? 1.0f : -1.0f)
                      - ((d->prevY >= 0.0f) ? 1.0f : -1.0f);
            d->frac -= TED_GAIN * ted * mid;
            if (d->frac >= 0.5f) {
                d->frac -= 1.0f;
                d->nextSymAt++;
            } else if (d->frac < -0.5f) {
                d->frac += 1.0f;
                d->nextSymAt--;
            }
        }
    }

    d->prevSymPos = symPos;
    d->prevFrac   = symFrac;
    d->prevY      = y;
    d->havePrevY  = true;
    return y;
}

static void dropLock(struct dstarDemod *d)
{
    d->locked    = false;
    d->state     = STATE_SEARCH;
    d->candidate = false;
    d->peakType  = SYNC_NONE;
    d->peakLevel = 0.0f;
    d->peakScore = 0.0f;
    d->havePrevY = false;
}

static void refineDataSync(struct dstarDemod *d, uint32_t lastBitPos)
{
    float bestMag = 0.0f;
    uint32_t bestAt = lastBitPos;
    struct syncFit bestFit = { 0.0f, 0.0f, 0.0f, 1.0f, SYNC_BITS };

    for (int off = -RESYNC_WINDOW; off <= RESYNC_WINDOW; off++) {
        uint32_t pos = (uint32_t)((int32_t)lastBitPos + off);
        /* Ensure pos + 1 is already written in ring */
        if ((int32_t)(d->writeIdx - pos) < 2)
            continue;
        struct syncFit fit = fitSync(d, &dataSyncTpl, pos);
        bool inv = (fit.score < 0.0f);
        float s   = fabsf(fit.score);
        float mag = fabsf(fit.level);
        if (inv == d->inverted && s >= TRACK_SCORE
            && fit.residual <= TRACK_RESIDUAL && fit.errors <= TRACK_ERRORS
            && mag > bestMag) {
            bestMag = mag;
            bestAt  = pos;
            bestFit = fit;
        }
    }

    if (bestMag > 1.0f) {
        d->level     = 0.7f * bestMag + 0.3f * d->level;
        d->dc        = bestFit.dc;
        d->dcNorm    = 0.0f;
        d->frac      = syncFraction(d, &dataSyncTpl, bestAt);
        d->nextSymAt = bestAt + SPS;
    }
}

static void streamBits(struct dstarDemod *d)
{
    /*
     * Keep streaming read index at least 3 samples behind writeIdx so both
     * atFrac(nextSymAt, frac) and refineDataSync(lastBitPos + 2) only read
     * written samples.
     */
    while (d->state != STATE_SEARCH
           && (int32_t)(d->writeIdx - d->nextSymAt) >= 3) {
        uint32_t symPos = d->nextSymAt;
        float symFrac   = d->frac;
        d->nextSymAt += SPS;

        float y = sliceBit(d, symPos, symFrac, true);
        uint8_t bit = (y >= 0.0f) ? 1u : 0u;

        if (d->state == STATE_HEADER) {
            d->hdrSoft[d->bitIdx++] = toSoftBit(y);
            if (d->bitIdx >= DSTAR_HDR_BITS) {
                uint16_t errPct = errSqToPct(d->frameErrSq, DSTAR_HDR_BITS);
                d->symbolError = errPct;

                /* Transition to Voice Frame 0 before callback */
                d->state        = STATE_VOICE;
                d->bitIdx       = 0u;
                d->voiceSeq     = 0u;
                d->missedSyncs  = 0u;
                d->badErrFrames = 0u;
                d->frameErrSq   = 0.0f;
                d->eotShift     = 0ULL;
                d->eotBitsSeen  = 0u;

                if (d->cb.onHeader != NULL)
                    d->cb.onHeader(d->hdrSoft, errPct, d->inverted, d->ctx);
                if (d->state == STATE_SEARCH)
                    break;
            }
        } else if (d->state == STATE_VOICE) {
            uint16_t bi = d->bitIdx;
            if ((bi & 7u) == 0u)
                d->voiceFrame[bi >> 3] = 0u;
            if (bit != 0u)
                d->voiceFrame[bi >> 3] |= (uint8_t)(1u << (bi & 7u));
            d->bitIdx = (uint16_t)(bi + 1u);

            /* Continuous 48-bit End-of-TX sync detector */
            d->eotShift = ((d->eotShift << 1) | (uint64_t)bit)
                        & 0xFFFFFFFFFFFFULL;
            if (d->eotBitsSeen < 48u)
                d->eotBitsSeen++;
            if (d->eotBitsSeen >= 48u
                && popcount64(d->eotShift ^ DSTAR_EOT_SYNC_48) <= 3) {
                dropLock(d);
                if (d->cb.onEot != NULL)
                    d->cb.onEot(d->ctx);
                break;
            }

            if (d->bitIdx >= DSTAR_DV_FRAME_BITS) {
                uint16_t errPct = errSqToPct(d->frameErrSq,
                                             DSTAR_DV_FRAME_BITS);
                d->symbolError = errPct;
                bool isSync = false;

                if (d->voiceSeq == 0u) {
                    int syncErrs =
                        popcount8((uint8_t)(d->voiceFrame[9]  ^ dstarDataSync[0]))
                      + popcount8((uint8_t)(d->voiceFrame[10] ^ dstarDataSync[1]))
                      + popcount8((uint8_t)(d->voiceFrame[11] ^ dstarDataSync[2]));
                    if (syncErrs <= TRACK_ERRORS) {
                        isSync          = true;
                        d->missedSyncs  = 0u;
                        d->badErrFrames = 0u;
                        refineDataSync(d, symPos);
                    } else {
                        d->missedSyncs++;
                    }
                } else {
                    if (errPct > 80u) {
                        if (d->badErrFrames < 255u)
                            d->badErrFrames++;
                    } else if (errPct <= 65u) {
                        d->badErrFrames = 0u;
                    }
                }

                d->voiceSeq   = (uint8_t)((d->voiceSeq + 1u) % DSTAR_SUPERFRAME_LEN);
                d->bitIdx     = 0u;
                d->frameErrSq = 0.0f;

                if (d->missedSyncs >= 3u || d->badErrFrames >= 30u) {
                    dropLock(d);
                    break;
                }

                if (d->cb.onVoiceFrame != NULL) {
                    d->cb.onVoiceFrame(d->voiceFrame, isSync, errPct,
                                       d->inverted, d->ctx);
                }
                if (d->state == STATE_SEARCH)
                    break;
            }
        }
    }
}

static void lockFromPeak(struct dstarDemod *d)
{
    const struct syncTemplate *tpl =
        (d->peakType == SYNC_HEADER) ? &hdrSyncTpl : &dataSyncTpl;

    d->syncAt      = d->peakAt;
    d->frac        = syncFraction(d, tpl, d->syncAt);
    d->level       = d->peakLevel;
    d->dc          = d->peakDc;
    d->dcNorm      = 0.0f;
    d->inverted    = (d->peakScoreSigned < 0.0f);
    d->locked      = true;
    d->frameErrSq  = 0.0f;
    d->bitIdx      = 0u;
    d->missedSyncs = 0u;
    d->badErrFrames = 0u;
    d->eotShift    = 0ULL;
    d->eotBitsSeen = 0u;
    d->havePrevY   = false;

    uint8_t type = d->peakType;
    d->candidate = false;
    d->peakType  = SYNC_NONE;
    d->peakLevel = 0.0f;
    d->peakScore = 0.0f;

    if (type == SYNC_HEADER) {
        d->state     = STATE_HEADER;
        d->nextSymAt = d->syncAt + SPS;
        streamBits(d);
        return;
    }

    /* Late-entry lock on 24-bit Data Sync (bytes 9..11 of voice frame 0) */
    d->state     = STATE_VOICE;
    d->voiceSeq  = 1u;
    d->nextSymAt = d->syncAt + SPS;

    /* Recover frame 0 (96 bits ending at syncAt) directly from the ring */
    uint32_t needBack = (DSTAR_DV_FRAME_BITS - 1u) * SPS + 2u;
    if (d->syncAt >= needBack) {
        memset(d->voiceFrame, 0, sizeof(d->voiceFrame));
        float errSq = 0.0f;
        float inv = d->inverted ? -1.0f : 1.0f;
        for (uint16_t k = 0u; k < DSTAR_DV_FRAME_BITS; k++) {
            uint32_t pos = d->syncAt
                         - (uint32_t)((DSTAR_DV_FRAME_BITS - 1u - k) * SPS);
            float raw = atFrac(d, pos, d->frac);
            float y = inv * (raw - d->dc) / d->level;
            uint8_t bit = (y >= 0.0f) ? 1u : 0u;
            float err = y - (bit ? 1.0f : -1.0f);
            errSq += err * err;
            if (bit != 0u)
                d->voiceFrame[k >> 3] |= (uint8_t)(1u << (k & 7u));
        }
        uint16_t errPct = errSqToPct(errSq, DSTAR_DV_FRAME_BITS);
        d->symbolError = errPct;
        if (d->cb.onVoiceFrame != NULL) {
            d->cb.onVoiceFrame(d->voiceFrame, true, errPct, d->inverted,
                               d->ctx);
        }
        if (d->state == STATE_SEARCH)
            return;
    }

    streamBits(d);
}

static void checkSearchPattern(struct dstarDemod *d, uint32_t cur,
                               const struct syncTemplate *tpl, uint8_t type)
{
    float y[SYNC_BITS];
    float sy = 0.0f;
    for (int j = 0; j < SYNC_BITS; j++) {
        y[j] = at(d, cur - (uint32_t)((SYNC_BITS - 1 - j) * (int)SPS));
        sy += y[j];
    }

    float my = sy / (float)SYNC_BITS;
    float syy = 0.0f;
    float suy = 0.0f;
    for (int j = 0; j < SYNC_BITS; j++) {
        float dy = y[j] - my;
        syy += dy * dy;
        suy += tpl->uCentered[j] * dy;
    }

    if (syy <= 1e-3f)
        return;

    float preScore = fabsf(suy) / sqrtf(syy * tpl->var);
    if (preScore < SEARCH_SCORE)
        return;

    struct syncFit fit = fitSync(d, tpl, cur);
    float s   = fabsf(fit.score);
    float mag = fabsf(fit.level);
    if (s >= SEARCH_SCORE && fit.residual <= SEARCH_RESIDUAL
        && fit.errors <= SEARCH_ERRORS && mag > 1.0f) {
        if (!d->candidate) {
            d->candidate    = true;
            d->candidateEnd = cur + PEAK_SAMPLES;
            d->peakLevel    = 0.0f;
            d->peakType     = SYNC_NONE;
        }
        /* Prefer header sync if both ever appear, else strongest peak */
        bool prefer = (type == SYNC_HEADER && d->peakType == SYNC_DATA);
        if (prefer || (type == d->peakType && mag > d->peakLevel)
            || (d->peakType == SYNC_NONE)) {
            d->peakAt          = cur;
            d->peakType        = type;
            d->peakLevel       = mag;
            d->peakScore       = s;
            d->peakScoreSigned = fit.score;
            d->peakDc          = fit.dc;
        }
    }
}

static void searchSync(struct dstarDemod *d, uint32_t cur)
{
    if (cur < (uint32_t)((SYNC_BITS - 1) * (int)SPS + 1))
        return;

    checkSearchPattern(d, cur, &hdrSyncTpl, SYNC_HEADER);
    checkSearchPattern(d, cur, &dataSyncTpl, SYNC_DATA);

    if (d->candidate && !after(d->candidateEnd, cur) && after(cur, d->peakAt))
        lockFromPeak(d);
}

void dstarDemod_init(struct dstarDemod *d,
                     const struct dstarDemodCallbacks *cb, void *ctx)
{
    if (d == NULL)
        return;

    initTables();
    memset(d, 0, sizeof(*d));
    if (cb != NULL)
        d->cb = *cb;
    d->ctx = ctx;
}

void dstarDemod_reset(struct dstarDemod *d)
{
    if (d == NULL)
        return;

    struct dstarDemodCallbacks cb = d->cb;
    void *ctx = d->ctx;
    dstarDemod_init(d, &cb, ctx);
}

void dstarDemod_feed(struct dstarDemod *d, const int16_t *samples,
                     size_t count)
{
    if (d == NULL || samples == NULL)
        return;

    for (size_t s = 0u; s < count; s++) {
        /* 2:1 boxcar decimation: 48 kHz -> 24 kHz */
        d->decimSum += (float)samples[s];
        if (++d->decimPhase < DSTAR_DEMOD_DECIM)
            continue;
        float v = d->decimSum * (1.0f / (float)DSTAR_DEMOD_DECIM);
        d->decimSum   = 0.0f;
        d->decimPhase = 0u;

        /* 21-tap matched LPF with doubled delay line */
        d->in[d->inPos]        = v;
        d->in[d->inPos + TAPS] = v;
        d->inPos = (d->inPos + 1u) % TAPS;
        const float *x = &d->in[d->inPos];
        float y = 0.0f;
        for (unsigned i = 0u; i < TAPS; i++)
            y += firTaps[i] * x[i];

        uint32_t cur = d->writeIdx++;
        d->ring[cur & MASK] = y;

        if (d->state == STATE_SEARCH)
            searchSync(d, cur);
        else
            streamBits(d);
    }
}

bool dstarDemod_locked(const struct dstarDemod *d)
{
    return (d != NULL) ? d->locked : false;
}

uint16_t dstarDemod_symbolError(const struct dstarDemod *d)
{
    return (d != NULL) ? d->symbolError : 0u;
}

bool dstarDemod_inverted(const struct dstarDemod *d)
{
    return (d != NULL) ? d->inverted : false;
}
