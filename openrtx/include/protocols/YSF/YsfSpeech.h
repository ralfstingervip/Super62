/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_YSF_SPEECH_H
#define OPENRTX_YSF_SPEECH_H

#include <stdint.h>
#include "protocols/YSF/YsfLink.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * YSF speech playback (CONFIG_YSF_VOICE): decodes YSF voice frames across all
 * three air codecs (DT=2 AMBE 2450 parameter bits, DT=0 soft AMBE 3600x2450,
 * DT=3 soft IMBE 7200x4400) using mbelib-neo and plays 8 kHz PCM on the
 * speaker. Without CONFIG_YSF_VOICE (or on non-Zephyr hosts), these functions
 * are no-op stubs.
 */

#ifdef __ZEPHYR__
/* Match DMR/NXDN/P25 speech/RX priority hierarchy */
#define YSF_SPEECH_PRIORITY (K_LOWEST_APPLICATION_THREAD_PRIO - 1)
#define YSF_RX_PRIORITY     (K_LOWEST_APPLICATION_THREAD_PRIO - 2)
#endif

/**
 * \brief Start the YSF speech playback thread (called on OpMode_YSF enable).
 */
void ysfSpeech_start(void);

/**
 * \brief Stop the YSF speech playback thread and release speaker audio.
 */
void ysfSpeech_stop(void);

/**
 * \brief Queue one decoded YSF voice frame (20 ms of speech).
 *
 * @param voice: voice frame payload and codec tag from YsfLink.
 */
void ysfSpeech_frame(const struct ysfVoiceData *voice);

/**
 * \brief Immediately drop queued and decoded frames (retune or user skip).
 */
void ysfSpeech_drop(void);

/**
 * \brief Read speech decoder statistics for diagnostics and logging.
 *
 * Any output pointer may be NULL.
 *
 * @param frames: total voice frames queued.
 * @param errors: cumulative vocoder/tribit errors reported.
 * @param played: PCM frames written to the speaker stream.
 * @param busy: bursts skipped because the speaker audio path was busy.
 * @param decodeUs: maximum single-frame decode duration, us.
 */
void ysfSpeech_stats(uint32_t *frames, uint32_t *errors, uint32_t *played,
                     uint32_t *busy, uint32_t *decodeUs);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_YSF_SPEECH_H */
