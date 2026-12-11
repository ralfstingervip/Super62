/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_DSTAR_DEMOD_H
#define OPENRTX_DSTAR_DEMOD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "protocols/DSTAR/DstarFec.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * D-STAR DV 4800 baud GMSK physical layer demodulator:
 *   - Input: 48 kHz signed 16-bit mono flat discriminator baseband
 *   - 2:1 boxcar decimation -> 24 kHz (5 samples/bit at 4800 baud)
 *   - 21-tap linear-phase matched LPF at 24 kHz (unit DC gain)
 *   - Automatic polarity (+1/-1) sync detection on:
 *       * Header Frame Sync: 24-bit 0x557650 (9-bit bit-sync tail + 15-bit FS)
 *       * Late-entry Data Sync: 24-bit 0xAAB468 ({0x55, 0x2D, 0x16} LSB-first)
 *   - Continuous polarity-safe DC tracking and Gardner timing recovery
 *   - 48-bit End-of-TX terminator detection (0xAAAAAAAA135E)
 *   - Emits 660 soft-bit headers and 12-byte DV voice frames (9B AMBE + 3B slow)
 */

#define DSTAR_DEMOD_IN_RATE  48000u
#define DSTAR_DEMOD_DECIM    2u
#define DSTAR_DEMOD_SPS      5u
#define DSTAR_DEMOD_TAPS     21u
#define DSTAR_DEMOD_RING     1024u

/* Sync bit patterns in MSB-first air transmission order */
#define DSTAR_FRAME_SYNC_24  0x557650u
#define DSTAR_DATA_SYNC_24   0xAAB468u
#define DSTAR_EOT_SYNC_48    0xAAAAAAAA135EULL

struct dstarDemodCallbacks {
    void (*onHeader)(const int8_t soft660[DSTAR_HDR_BITS], uint16_t symErr,
                     bool inverted, void *ctx);
    void (*onVoiceFrame)(const uint8_t frame12[DSTAR_DV_FRAME_BYTES],
                         bool isSync, uint16_t symErr, bool inverted,
                         void *ctx);
    void (*onEot)(void *ctx);
};

struct dstarDemod {
    /* Decimation & 21-tap matched LPF */
    float    decimSum;
    uint8_t  decimPhase;
    float    in[2u * DSTAR_DEMOD_TAPS];
    unsigned inPos;

    /* 24 kHz filtered sample ring (4 KB) */
    float    ring[DSTAR_DEMOD_RING];
    uint32_t writeIdx;

    /* Engine state: 0=search, 1=header, 2=voice */
    uint8_t  state;
    bool     candidate;
    uint8_t  peakType;
    uint32_t candidateEnd;

    /* Peak tracking during search */
    uint32_t peakAt;
    float    peakLevel;
    float    peakScore;
    float    peakScoreSigned;
    float    peakDc;

    /* Active symbol timing, DC, and Gardner TED state */
    uint32_t syncAt;
    uint32_t nextSymAt;
    uint32_t prevSymPos;
    float    prevFrac;
    float    prevY;
    bool     havePrevY;
    float    frac;
    float    level;
    float    dc;
    float    dcNorm;
    float    frameErrSq;

    /* Header / Voice assembly state */
    uint16_t bitIdx;
    uint8_t  voiceSeq;
    uint8_t  missedSyncs;
    uint8_t  badErrFrames;
    uint64_t eotShift;
    uint32_t eotBitsSeen;
    int8_t   hdrSoft[DSTAR_HDR_BITS];
    uint8_t  voiceFrame[DSTAR_DV_FRAME_BYTES];

    /* Public status */
    bool     locked;
    bool     inverted;
    uint16_t symbolError;

    /* Callbacks */
    struct dstarDemodCallbacks cb;
    void                      *ctx;
};

/**
 * \brief Initialise the D-STAR 4800 baud GMSK demodulator.
 *
 * @param d: demodulator instance.
 * @param cb: optional callback table (copied; may be NULL).
 * @param ctx: opaque context pointer passed to callbacks.
 */
void dstarDemod_init(struct dstarDemod *d,
                     const struct dstarDemodCallbacks *cb, void *ctx);

/**
 * \brief Reset demodulator state (retune / stream gap), preserving callbacks.
 *
 * @param d: demodulator instance.
 */
void dstarDemod_reset(struct dstarDemod *d);

/**
 * \brief Feed 48 kHz signed 16-bit flat discriminator audio samples.
 *
 * @param d: demodulator instance.
 * @param samples: input PCM sample array.
 * @param count: number of samples.
 */
void dstarDemod_feed(struct dstarDemod *d, const int16_t *samples,
                     size_t count);

/**
 * \brief Return true while locked to a D-STAR DV signal.
 *
 * @param d: demodulator instance.
 * @return true if locked.
 */
bool dstarDemod_locked(const struct dstarDemod *d);

/**
 * \brief Return the latest RMS symbol error percentage (0..999).
 *
 * @param d: demodulator instance.
 * @return symbol error in percent.
 */
uint16_t dstarDemod_symbolError(const struct dstarDemod *d);

/**
 * \brief Return true if the locked signal has inverted polarity.
 *
 * @param d: demodulator instance.
 * @return true if inverted.
 */
bool dstarDemod_inverted(const struct dstarDemod *d);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_DSTAR_DEMOD_H */
