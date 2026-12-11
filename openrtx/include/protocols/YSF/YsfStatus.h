/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_YSF_STATUS_H
#define OPENRTX_YSF_STATUS_H

#include <stdbool.h>
#include <stdint.h>
#include "protocols/YSF/YsfLink.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Thread-safe Yaesu System Fusion (YSF) receiver status snapshot for UI and
 * telemetry. All shared state is guarded by an internal pthread_mutex_t;
 * callers read a consistent copy via ysf_getStatus().
 */

#define YSF_STATUS_RECENT  12
#define YSF_STATUS_HANG_MS 3000 /**< Keep ended call shown this long, ms */

struct ysfStatusCall {
    struct ysfCallInfo call;
    long long start; /**< Tick the call started, ms */
    long long last;  /**< Tick it was last heard or ended, ms */
    bool active;     /**< Call currently active */
};

struct ysfFilter {
    uint8_t dgIdFilter; /**< 0 = Any (DG-ID 00), 1..99 = match DG-ID */
};

struct ysfStatus {
    bool locked;
    uint8_t lastDgId;
    uint8_t lastDt;
    struct ysfStatusCall current;
    struct ysfStatusCall recent[YSF_STATUS_RECENT]; /**< Newest first */
    uint8_t nRecent;
    bool recentStopped;   /**< Newest recent call was stopped on keypad */
    uint16_t symbolError; /**< Symbol error, % (0..999) */
    bool inverted;
    uint32_t goodFrames;
    uint32_t badFrames;
    uint32_t tunedHz;
};

/**
 * \brief Copy a thread-safe snapshot of the current YSF status.
 *
 * @param out: destination status struct.
 */
void ysf_getStatus(struct ysfStatus *out);

/**
 * \brief Return whether a YSF call is currently active (0-byte stack copy).
 *
 * @return true if status.current.active is set.
 */
bool ysf_statusActive(void);

/**
 * \brief Return the number of stored recent YSF calls (0-byte stack copy).
 *
 * @return recent call count (0..YSF_STATUS_RECENT).
 */
uint8_t ysf_statusRecentCount(void);

/**
 * \brief Return whether the active YSF call was manually stopped.
 *
 * @return true if manually stopped and not yet superseded by a new call.
 */
bool ysf_statusCallStopped(void);

/**
 * \brief Return the call to display.
 *
 * Returns the active call if one is in progress, else the most recent ended
 * call within YSF_STATUS_HANG_MS (unless manually stopped), else NULL.
 * The returned pointer points into status.
 *
 * @param status: status snapshot obtained from ysf_getStatus().
 * @param now: current system tick, ms.
 * @return pointer to call to display, or NULL.
 */
const struct ysfStatusCall *ysf_shownCall(const struct ysfStatus *status,
                                          long long now);

/**
 * \brief Reset receiver status for a new frequency or mode entry.
 *
 * Preserves the recent call history.
 *
 * @param tunedHz: tuned receive frequency, Hz.
 */
void ysf_statusReset(uint32_t tunedHz);

/**
 * \brief Update Layer 1/2 demodulator and link signal statistics.
 *
 * @param locked: true when frame sync is locked.
 * @param symbolError: symbol error metric in percent (0..999).
 * @param inverted: true if RX polarity inversion is active.
 * @param goodFrames: cumulative count of valid FICH frames.
 * @param badFrames: cumulative count of invalid FICH frames.
 */
void ysf_statusSignal(bool locked, uint16_t symbolError, bool inverted,
                      uint32_t goodFrames, uint32_t badFrames);

/**
 * \brief Record the last decoded FICH DG-ID and data type.
 *
 * @param dgId: decoded DG-ID (0..99).
 * @param dt: decoded data type (YSF_DT_*).
 */
void ysf_statusFich(uint8_t dgId, uint8_t dt);

/**
 * \brief Record the start of a new YSF call.
 *
 * @param call: decoded call metadata.
 * @param now: current system tick, ms.
 */
void ysf_statusCallStart(const struct ysfCallInfo *call, long long now);

/**
 * \brief Update metadata for an ongoing YSF call.
 *
 * @param call: updated call metadata.
 * @param now: current system tick, ms.
 */
void ysf_statusCallUpdate(const struct ysfCallInfo *call, long long now);

/**
 * \brief Record end of the active YSF call or hide a hanging call.
 *
 * @param now: current system tick, ms.
 * @param manualStop: true when ended/hidden by user skip action.
 */
void ysf_statusCallEnd(long long now, bool manualStop);

/**
 * \brief Update YSF DG-ID receive filter settings.
 *
 * @param filter: new filter configuration.
 */
void ysf_setFilter(const struct ysfFilter *filter);

/**
 * \brief Copy the current YSF filter settings atomically.
 *
 * @param out: destination filter struct.
 */
void ysf_getFilter(struct ysfFilter *out);

/**
 * \brief Request skipping/muting the active or hanging call (from UI).
 */
void ysf_requestSkip(void);

/**
 * \brief Consume a pending skip request (called by OpMode_YSF).
 *
 * @return true if a skip was requested since the last call.
 */
bool ysf_takeSkip(void);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_YSF_STATUS_H */
