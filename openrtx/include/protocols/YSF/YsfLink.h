/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_YSF_LINK_H
#define OPENRTX_YSF_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "protocols/YSF/YsfDemod.h"
#include "protocols/YSF/YsfFec.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Yaesu System Fusion (YSF) Layer 2 link parser:
 *   - FICH decode & DG-ID filtering (0 = Any, 1..99 = match fich.sq)
 *   - Header / Terminator Long DCH (CSD1: dst+src, CSD2: down+up)
 *   - Comm DT=2 (V/D Mode 2 / DN): Short DCH (FN=0..5) + 5x AMBE 2450
 *   - Comm DT=0 (V/D Mode 1 / DN1): Long DCH (FN=0..2) + 5x AMBE 3600x2450
 *   - Comm DT=3 (Voice FR / VW): 5x IMBE 7200x4400
 *   - Comm DT=1 (Data FR): call metadata without speech synthesis
 *   - Stale call timeout after 1200 ms without valid frames
 */

#define YSF_CALL_MAX        11   /**< 10 ASCII callsign chars + NUL */
#define YSF_CALL_TIMEOUT_MS 1200 /**< Stale call timeout, ms */

enum ysfVoiceCodec {
    YSF_CODEC_NONE     = 0,
    YSF_CODEC_AMBE2450_D = 1,
    YSF_CODEC_AMBE3600 = 2,
    YSF_CODEC_IMBE7200 = 3
};

struct ysfVoiceData {
    enum ysfVoiceCodec codec;
    uint8_t            errs;
    union {
        char              ambe_d[49];
        struct ysfSoftBit ambeFr[4][24];
        struct ysfSoftBit imbeFr[8][23];
    } u;
};

struct ysfCallInfo {
    char    src[YSF_CALL_MAX];
    char    dst[YSF_CALL_MAX];
    char    down[YSF_CALL_MAX];
    char    up[YSF_CALL_MAX];
    char    radioId[6];
    uint8_t dt;
    uint8_t cm;
    uint8_t mr;
    uint8_t dgId;
    bool    voip;
    bool    active;
};

struct ysfLinkCallbacks {
    void (*onVoice)(const struct ysfVoiceData *voice, void *ctx);
    void (*onCallStart)(const struct ysfCallInfo *call, void *ctx);
    void (*onCallUpdate)(const struct ysfCallInfo *call, void *ctx);
    void (*onCallEnd)(const struct ysfCallInfo *call, void *ctx);
    void (*onFich)(const struct ysfFich *fich, bool accepted, void *ctx);
};

struct ysfLink {
    struct ysfLinkCallbacks cb;
    void                   *ctx;
    struct ysfCallInfo      call;
    struct ysfVoiceData     voice;
    uint8_t                 dchSoft[360];
    uint8_t                 dgIdFilter;
    long long               lastFrameMs;
    uint32_t                goodFrames;
    uint32_t                badFrames;
};

/**
 * \brief Initialise the YSF Layer 2 link parser.
 *
 * @param l: link parser instance.
 * @param cb: optional callback table (copied; may be NULL).
 * @param ctx: opaque context pointer passed to all callbacks.
 */
void ysfLink_init(struct ysfLink *l, const struct ysfLinkCallbacks *cb,
                  void *ctx);

/**
 * \brief Reset link state and counters, preserving callbacks and DG-ID filter.
 *
 * @param l: link parser instance.
 */
void ysfLink_reset(struct ysfLink *l);

/**
 * \brief Set the RX DG-ID squelch filter.
 *
 * @param l: link parser instance.
 * @param dgId: 0 = Any (open squelch), 1..99 = match fich.sq == dgId.
 */
void ysfLink_setDgIdFilter(struct ysfLink *l, uint8_t dgId);

/**
 * \brief Process one demodulated 480-dibit YSF frame.
 *
 * @param l: link parser instance.
 * @param frame: demodulated frame from YsfDemod.
 * @param nowMs: current monotonic timestamp in milliseconds.
 */
void ysfLink_frame(struct ysfLink *l, const struct ysfDemodFrame *frame,
                   long long nowMs);

/**
 * \brief Periodic tick to expire stale active calls after 1200 ms.
 *
 * @param l: link parser instance.
 * @param nowMs: current monotonic timestamp in milliseconds.
 */
void ysfLink_tick(struct ysfLink *l, long long nowMs);

/**
 * \brief Return count of frames with valid FICH.
 *
 * @param l: link parser instance.
 * @return good frame count.
 */
uint32_t ysfLink_goodFrames(const struct ysfLink *l);

/**
 * \brief Return count of frames with failed FICH decode.
 *
 * @param l: link parser instance.
 * @return bad frame count.
 */
uint32_t ysfLink_badFrames(const struct ysfLink *l);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_YSF_LINK_H */
