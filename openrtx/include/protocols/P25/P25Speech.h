/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_P25_SPEECH_H
#define OPENRTX_P25_SPEECH_H

#include <stdint.h>
#include "protocols/P25/P25Link.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * P25 Phase 1 IMBE 7200x4400 speech playback (CONFIG_P25_VOICE): decodes
 * deinterleaved soft-decision IMBE frames using mbelib-neo and plays 8 kHz
 * PCM on the speaker. Without CONFIG_P25_VOICE (or on non-Zephyr hosts),
 * these functions are no-op stubs.
 */

#ifdef __ZEPHYR__
/* Match DMR/NXDN speech/RX priority hierarchy */
#define P25_SPEECH_PRIORITY (K_LOWEST_APPLICATION_THREAD_PRIO - 1)
#define P25_RX_PRIORITY     (K_LOWEST_APPLICATION_THREAD_PRIO - 2)
#endif

/**
 * Start the IMBE playback thread (called when OpMode_P25 is enabled).
 */
void p25Speech_start(void);

/**
 * Stop the IMBE playback thread and release speaker audio (OpMode_P25 exit).
 */
void p25Speech_stop(void);

/**
 * Queue one deinterleaved 144-bit soft-decision IMBE frame (20 ms of speech).
 */
void p25Speech_frame(const struct p25SoftBit imbeFr[8][23]);

/**
 * Immediately drop queued and decoded frames (retune, skip, or encryption).
 */
void p25Speech_drop(void);

/**
 * Sound a brief two-tone emergency alert over the speaker.
 */
void p25Speech_alert(void);

/**
 * Read speech decoder statistics for diagnostics and logging.
 */
void p25Speech_stats(uint32_t *frames, uint32_t *errors, uint32_t *played,
                     uint32_t *busy, uint32_t *decodeUs);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_P25_SPEECH_H */
