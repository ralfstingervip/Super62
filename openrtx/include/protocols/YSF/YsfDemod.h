/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_YSF_DEMOD_H
#define OPENRTX_YSF_DEMOD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Yaesu System Fusion (YSF) C4FM physical layer demodulator:
 *   - Input: 48 kHz signed 16-bit mono discriminator baseband
 *   - 2:1 boxcar decimation -> 24 kHz (5 samples/symbol at 4800 baud)
 *   - 41-tap linear-phase C4FM FIR (5-tap boxcar convolved with 37-tap
 *     Blackman-windowed sinc LPF at fc = 3600 Hz, unit DC gain)
 *   - 20-dibit Frame Sync (0xD471C9634D) correlation with automatic
 *     polarity detection and parabolic fractional timing
 *   - Continuous polarity-safe forward DC-wander tracking and locked
 *     narrow-window re-sync, emitting 480-dibit frames every 100 ms
 */

#define YSF_DEMOD_IN_RATE    48000
#define YSF_DEMOD_DECIM      2
#define YSF_DEMOD_SPS        5
#define YSF_DEMOD_TAPS       41
#define YSF_DEMOD_RING       512

#define YSF_FRAME_DIBITS     480
#define YSF_SYNC_DIBITS      20
#define YSF_FICH_DIBITS      100
#define YSF_PAYLOAD_DIBITS   360
#define YSF_FRAME_SOFT_BITS  (YSF_FRAME_DIBITS * 2)

/**
 * Demodulated 100 ms YSF frame (FS + FICH + 5 payload blocks).
 *
 * softBits polarity: 0 = confident 0, 127/128 = uncertain, 255 = confident 1.
 */
struct ysfDemodFrame {
    uint8_t  dibits[YSF_FRAME_DIBITS];
    uint8_t  softBits[YSF_FRAME_SOFT_BITS];
    uint16_t symbolError; /**< Frame RMS symbol error, % (0..999) */
    bool     inverted;    /**< True if discriminator polarity was inverted */
};

typedef void (*ysfDemodFrameCb)(const struct ysfDemodFrame *frame, void *ctx);

struct ysfDemod {
    /* Decimation & 41-tap FIR filter */
    float    decimSum;
    uint8_t  decimPhase;
    float    in[2 * YSF_DEMOD_TAPS];
    unsigned inPos;

    /* Compact 2 KB filtered sample ring */
    float    ring[YSF_DEMOD_RING];
    uint32_t writeIdx;

    /* Engine state: 0=search, 1=stream, 2=resync */
    uint8_t  state;
    bool     candidate;
    uint32_t candidateEnd;
    uint32_t expectedSyncAt;
    uint32_t lastSyncSample;

    /* Peak tracking during search / resync */
    uint32_t peakAt;
    float    peakLevel;
    float    peakScore;
    float    peakScoreSigned;
    float    peakDc;

    /* Active frame timing & slicer parameters */
    uint32_t syncAt;
    uint32_t nextSymAt;
    uint16_t symIdx;
    float    frac;
    float    syncScore;
    float    level;
    float    dc;
    float    dcNorm;
    float    frameErrSq;

    /* Public status */
    bool     locked;
    bool     inverted;
    uint16_t symbolError;

    /* Output frame buffer (kept in struct to stay off stack) */
    struct ysfDemodFrame frame;

    /* Callback */
    ysfDemodFrameCb cb;
    void           *ctx;
};

/**
 * \brief Initialise the YSF C4FM demodulator.
 *
 * @param d: demodulator instance.
 * @param cb: frame callback invoked for each 480-dibit frame.
 * @param ctx: opaque context pointer passed to cb.
 */
void ysfDemod_init(struct ysfDemod *d, ysfDemodFrameCb cb, void *ctx);

/**
 * \brief Reset demodulator state (retune / stream gap), preserving callback.
 *
 * @param d: demodulator instance.
 */
void ysfDemod_reset(struct ysfDemod *d);

/**
 * \brief Feed 48 kHz signed 16-bit flat discriminator audio samples.
 *
 * @param d: demodulator instance.
 * @param samples: input PCM sample array.
 * @param count: number of samples.
 */
void ysfDemod_feed(struct ysfDemod *d, const int16_t *samples, size_t count);

/**
 * \brief Return true while locked to a YSF C4FM signal.
 *
 * @param d: demodulator instance.
 * @return true if locked.
 */
bool ysfDemod_locked(const struct ysfDemod *d);

/**
 * \brief Return the latest RMS symbol error percentage (0..999).
 *
 * @param d: demodulator instance.
 * @return symbol error in percent of the outer level.
 */
uint16_t ysfDemod_symbolError(const struct ysfDemod *d);

/**
 * \brief Return true if the locked signal has inverted polarity.
 *
 * @param d: demodulator instance.
 * @return true if inverted.
 */
bool ysfDemod_inverted(const struct ysfDemod *d);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_YSF_DEMOD_H */
