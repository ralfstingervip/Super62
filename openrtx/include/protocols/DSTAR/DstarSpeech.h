/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_DSTAR_SPEECH_H
#define OPENRTX_DSTAR_SPEECH_H

#include <stdint.h>
#include "protocols/DSTAR/DstarFec.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * D-STAR DV speech playback (CONFIG_DSTAR_VOICE): decodes 9-byte AMBE
 * 3600x2400 voice frames via mbelib-neo (mbe_decodeDStarDVData +
 * mbe_processAmbe3600x2400Framef) and plays 8 kHz PCM on the speaker.
 * Shares the DTCM vocoder scratchpad and PSRAM stacks/FIFO with DMR/P25/YSF.
 * Without CONFIG_DSTAR_VOICE (or on non-Zephyr hosts), these are no-op stubs.
 */

#ifdef __ZEPHYR__
/* Match DMR/NXDN/P25/YSF speech/RX priority hierarchy */
#define DSTAR_SPEECH_PRIORITY (K_LOWEST_APPLICATION_THREAD_PRIO - 1)
#define DSTAR_RX_PRIORITY     (K_LOWEST_APPLICATION_THREAD_PRIO - 2)
#endif

/**
 * \brief Start the D-STAR speech playback thread (called on OpMode_DSTAR enable).
 */
void dstarSpeech_start(void);

/**
 * \brief Stop the D-STAR speech playback thread and release speaker audio.
 */
void dstarSpeech_stop(void);

/**
 * \brief Queue one 9-byte D-STAR AMBE 3600x2400 voice frame (20 ms of speech).
 *
 * @param ambe9: 9-byte D-STAR DV voice payload from DstarLink.
 */
void dstarSpeech_frame(const uint8_t ambe9[DSTAR_DV_VOICE_BYTES]);

/**
 * \brief Immediately drop queued and decoded frames (retune or user skip).
 */
void dstarSpeech_drop(void);

/**
 * \brief Read speech decoder statistics for diagnostics and logging.
 *
 * Any output pointer may be NULL.
 *
 * @param frames: total voice frames queued.
 * @param errors: cumulative vocoder errors reported.
 * @param played: PCM frames written to the speaker stream.
 * @param busy: bursts skipped because the speaker audio path was busy.
 * @param decodeUs: maximum single-frame decode duration, us.
 */
void dstarSpeech_stats(uint32_t *frames, uint32_t *errors, uint32_t *played,
                       uint32_t *busy, uint32_t *decodeUs);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_DSTAR_SPEECH_H */
