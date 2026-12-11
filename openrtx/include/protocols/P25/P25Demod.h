/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_P25_DEMOD_H
#define OPENRTX_P25_DEMOD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * P25 Phase 1 C4FM physical layer demodulator (TIA-102.BAAA):
 *   - Input: 48 kHz signed 16-bit mono discriminator baseband
 *   - 2:1 boxcar decimation -> 24 kHz (5 samples/symbol at 4800 baud)
 *   - 41-tap linear-phase FIR (5-tap boxcar convolved with 37-tap
 *     Blackman-windowed sinc LPF at fc = 3600 Hz, unit DC gain)
 *   - 48-bit Frame Sync (0x5575F5FF77FF) correlation with automatic
 *     polarity detection and parabolic fractional timing
 *   - Streaming symbol-by-symbol emission with polarity-safe forward
 *     DC-wander tracking and locked narrow-window re-sync
 */

#define P25_DEMOD_IN_RATE 48000
#define P25_DEMOD_DECIM   2
#define P25_DEMOD_SPS     (10 / P25_DEMOD_DECIM)
#define P25_DEMOD_TAPS    41
#define P25_DEMOD_RING    512

/** Action returned by the link layer's symbol callback */
enum p25DemodAction {
    P25_DEMOD_CONTINUE   = 0, /**< Keep streaming symbols of this frame */
    P25_DEMOD_FRAME_DONE = 1, /**< Frame ended cleanly; expect next FS */
    P25_DEMOD_ABORT      = 2  /**< Frame invalid; drop back to FS search */
};

typedef void (*p25DemodSyncFn)(void *ctx);
typedef enum p25DemodAction (*p25DemodSymbolFn)(uint8_t dibit, float softSym,
                                                uint8_t msbConf,
                                                uint8_t lsbConf, void *ctx);
typedef void (*p25DemodLostFn)(void *ctx);

/** Ideal normalized C4FM level for a dibit (0..3) */
static inline float p25_dibitToLevel(uint8_t dibit)
{
    static const float levels[4] = {
         1.0f / 3.0f,
         1.0f,
        -1.0f / 3.0f,
        -1.0f
    };
    return levels[dibit & 3u];
}

struct p25Demod {
    /* Decimation & 41-tap FIR filter */
    float decimSum;
    uint8_t decimPhase;
    float in[2 * P25_DEMOD_TAPS];
    unsigned inPos;

    /* Compact 2 KB filtered sample ring */
    float ring[P25_DEMOD_RING];
    uint32_t writeIdx;

    /* Engine state: 0=search, 1=stream, 2=resync */
    uint8_t state;
    bool candidate;
    uint32_t candidateEnd;
    uint32_t expectedSyncAt;
    uint32_t lastSyncSample;

    /* Peak tracking during search / resync */
    uint32_t peakAt;
    float peakLevel;
    float peakScore;
    float peakScoreSigned;
    float peakDc;

    /* Active frame timing & slicer parameters */
    uint32_t syncAt;
    uint32_t nextSymAt;
    float frac;
    float syncScore;
    float level;
    float dc;
    float dcNorm;
    float errEma;

    /* Public status */
    bool locked;
    bool inverted;
    uint8_t symbolError; /**< Running symbol RMS error, 0..100% */

    /* Callbacks */
    p25DemodSyncFn onSync;
    p25DemodSymbolFn onSymbol;
    p25DemodLostFn onLost;
    void *ctx;
};

/**
 * Initialise the P25 C4FM demodulator.
 */
void p25Demod_init(struct p25Demod *d, p25DemodSyncFn onSync,
                   p25DemodSymbolFn onSymbol, p25DemodLostFn onLost,
                   void *ctx);

/**
 * Reset demodulator state (retune / stream gap), preserving callbacks.
 */
void p25Demod_reset(struct p25Demod *d);

/**
 * Feed 48 kHz signed 16-bit discriminator baseband samples.
 */
void p25Demod_process(struct p25Demod *d, const int16_t *samples,
                      size_t count);

/**
 * Return true while locked to a P25 C4FM signal.
 */
bool p25Demod_locked(const struct p25Demod *d);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_P25_DEMOD_H */
