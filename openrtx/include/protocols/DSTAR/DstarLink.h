/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_DSTAR_LINK_H
#define OPENRTX_DSTAR_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "protocols/DSTAR/DstarFec.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * D-STAR DV Layer 2 link parser:
 *   - Decodes 660 soft-bit RF headers into callsign metadata (RPT2/RPT1/UR/MY/MY2)
 *   - Extracts 9-byte AMBE 3600x2400 voice frames for the speech decoder
 *   - Descrambles 3-byte slow data per non-sync voice frame and reassembles
 *     2-frame (6-byte) slow-data mini-packets:
 *       * 0x40..0x43: 20-character text message
 *       * 0x50..0x55: embedded 41-byte radio header recovery on late entry
 *   - Tracks call lifecycle (start, update, EOT end, 1200 ms stale timeout)
 */

#define DSTAR_CALL_MAX        9u    /**< 8 ASCII callsign chars + NUL */
#define DSTAR_EXT_MAX         5u    /**< 4 ASCII MY2 suffix chars + NUL */
#define DSTAR_TEXT_MAX        21u   /**< 20 ASCII slow-data message chars + NUL */
#define DSTAR_CALL_TIMEOUT_MS 1200  /**< Stale call timeout, ms */

struct dstarCallInfo {
    uint8_t flag1;
    uint8_t flag2;
    uint8_t flag3;
    char    my[DSTAR_CALL_MAX];
    char    my2[DSTAR_EXT_MAX];
    char    ur[DSTAR_CALL_MAX];
    char    rpt1[DSTAR_CALL_MAX];
    char    rpt2[DSTAR_CALL_MAX];
    char    text[DSTAR_TEXT_MAX];
    bool    active;
};

struct dstarLinkCallbacks {
    void (*onVoice)(const uint8_t ambe9[DSTAR_DV_VOICE_BYTES], void *ctx);
    void (*onCallStart)(const struct dstarCallInfo *call, void *ctx);
    void (*onCallUpdate)(const struct dstarCallInfo *call, void *ctx);
    void (*onCallEnd)(const struct dstarCallInfo *call, void *ctx);
};

struct dstarLink {
    struct dstarLinkCallbacks cb;
    void                     *ctx;
    struct dstarCallInfo      call;

    /* Slow-data 2-frame mini-packet reassembly */
    uint8_t  slowPhase;
    uint8_t  slowMini[6];
    uint8_t  textBuf[20];
    uint8_t  textMask;
    uint8_t  slowHdr[DSTAR_HDR_BYTES];
    uint8_t  slowHdrLen;

    long long lastFrameMs;
    uint32_t  goodFrames;
    uint32_t  badFrames;
};

/**
 * \brief Initialise the D-STAR Layer 2 link parser.
 *
 * @param l: link parser instance.
 * @param cb: optional callback table (copied; may be NULL).
 * @param ctx: opaque context pointer passed to all callbacks.
 */
void dstarLink_init(struct dstarLink *l, const struct dstarLinkCallbacks *cb,
                    void *ctx);

/**
 * \brief Reset link state and frame counters, preserving callbacks.
 *
 * @param l: link parser instance.
 */
void dstarLink_reset(struct dstarLink *l);

/**
 * \brief Parse a verified 41-byte D-STAR radio header into dstarCallInfo.
 *
 * Verifies the CRC-16-CCITT before populating flags and trimmed ASCII strings.
 * Preserves out->text and out->active untouched.
 *
 * @param hdr41: 41-byte radio header.
 * @param out: destination call info struct.
 * @return true if CRC-16 passes and fields were parsed.
 */
bool dstarLink_parseHeader(const uint8_t hdr41[DSTAR_HDR_BYTES],
                           struct dstarCallInfo *out);

/**
 * \brief Process a demodulated 660-soft-bit D-STAR radio header.
 *
 * @param l: link parser instance.
 * @param soft660: 660 signed soft bits from DstarDemod.
 * @param nowMs: current monotonic timestamp in milliseconds.
 */
void dstarLink_header(struct dstarLink *l,
                      const int8_t soft660[DSTAR_HDR_BITS], long long nowMs);

/**
 * \brief Process one demodulated 12-byte D-STAR DV voice frame.
 *
 * @param l: link parser instance.
 * @param frame12: 9 bytes AMBE 3600x2400 + 3 bytes slow data/sync.
 * @param isSync: true when frame carries Data Sync {0x55, 0x2D, 0x16}.
 * @param nowMs: current monotonic timestamp in milliseconds.
 */
void dstarLink_voiceFrame(struct dstarLink *l,
                          const uint8_t frame12[DSTAR_DV_FRAME_BYTES],
                          bool isSync, long long nowMs);

/**
 * \brief Process an End-of-TX terminator from DstarDemod.
 *
 * @param l: link parser instance.
 * @param nowMs: current monotonic timestamp in milliseconds.
 */
void dstarLink_eot(struct dstarLink *l, long long nowMs);

/**
 * \brief Periodic tick to expire stale calls after DSTAR_CALL_TIMEOUT_MS.
 *
 * @param l: link parser instance.
 * @param nowMs: current monotonic timestamp in milliseconds.
 */
void dstarLink_tick(struct dstarLink *l, long long nowMs);

/**
 * \brief Return cumulative count of valid headers and voice frames.
 *
 * @param l: link parser instance.
 * @return good frame count.
 */
uint32_t dstarLink_goodFrames(const struct dstarLink *l);

/**
 * \brief Return cumulative count of failed header decodes.
 *
 * @param l: link parser instance.
 * @return bad frame count.
 */
uint32_t dstarLink_badFrames(const struct dstarLink *l);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_DSTAR_LINK_H */
