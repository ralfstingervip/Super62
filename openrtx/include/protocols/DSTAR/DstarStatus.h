/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_DSTAR_STATUS_H
#define OPENRTX_DSTAR_STATUS_H

#include <stdbool.h>
#include <stdint.h>
#include "protocols/DSTAR/DstarLink.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Thread-safe D-STAR DV receiver status snapshot and 12-entry recent-calls
 * ring for UI and telemetry. All shared state is guarded by an internal
 * pthread_mutex_t; callers read a consistent copy via dstarStatus_get().
 */

#define DSTAR_STATUS_RECENT  12u
#define DSTAR_STATUS_HANG_MS 3000 /**< Keep ended call shown this long, ms */

struct dstarStatusCall {
    struct dstarCallInfo call;
    long long            start;  /**< Tick the call started, ms */
    long long            last;   /**< Tick it was last heard or ended, ms */
    bool                 active; /**< Call currently active */
};

struct dstarStatus {
    bool                   lock;
    bool                   callActive;
    bool                   inverted;
    uint16_t               symErr; /**< RMS symbol error, % (0..999) */
    uint32_t               good;
    uint32_t               bad;
    uint32_t               tunedHz;
    struct dstarStatusCall current;
    struct dstarStatusCall recent[DSTAR_STATUS_RECENT]; /**< Newest first */
    uint8_t                nRecent;
    bool                   recentStopped; /**< Newest recent call manually skipped */
};

/**
 * \brief Copy a thread-safe snapshot of the current D-STAR status.
 *
 * @param out: destination status struct.
 */
void dstarStatus_get(struct dstarStatus *out);

/**
 * \brief Return whether a D-STAR call is currently active (0-byte stack copy).
 *
 * @return true if a call is active.
 */
bool dstarStatus_active(void);

/**
 * \brief Return the number of stored recent D-STAR calls (0-byte stack copy).
 *
 * @return recent call count (0..DSTAR_STATUS_RECENT).
 */
uint8_t dstarStatus_recentCount(void);

/**
 * \brief Copy one recent call entry by index (0 = newest).
 *
 * @param index: index into recent call list.
 * @param out: destination call struct.
 * @return true if index was valid and copied.
 */
bool dstarStatus_recent(uint8_t index, struct dstarStatusCall *out);

/**
 * \brief Return whether the active D-STAR call was manually stopped.
 *
 * @return true if manually stopped and not yet superseded by a new call.
 */
bool dstarStatus_callStopped(void);

/**
 * \brief Return the call to display.
 *
 * Returns the active call if one is in progress, else the most recent ended
 * call within DSTAR_STATUS_HANG_MS (unless manually stopped), else NULL.
 * The returned pointer points into status.
 *
 * @param status: status snapshot obtained from dstarStatus_get().
 * @param now: current system tick, ms.
 * @return pointer to call to display, or NULL.
 */
const struct dstarStatusCall *dstarStatus_shownCall(
    const struct dstarStatus *status, long long now);

/**
 * \brief Reset receiver status for a new frequency or mode entry.
 *
 * Preserves the recent call history.
 *
 * @param tunedHz: tuned receive frequency, Hz.
 */
void dstarStatus_reset(uint32_t tunedHz);

/**
 * \brief Clear all D-STAR status and recent call history.
 */
void dstarStatus_clear(void);

/**
 * \brief Update Layer 1/2 demodulator and link signal statistics.
 *
 * @param locked: true when sync is locked.
 * @param symErr: symbol error metric in percent (0..999).
 * @param inverted: true if RX polarity inversion is active.
 * @param good: cumulative count of valid headers and voice frames.
 * @param bad: cumulative count of failed header decodes.
 */
void dstarStatus_signal(bool locked, uint16_t symErr, bool inverted,
                        uint32_t good, uint32_t bad);

/**
 * \brief Record the start of a new D-STAR call.
 *
 * @param call: decoded call metadata.
 * @param now: current system tick, ms.
 */
void dstarStatus_callStart(const struct dstarCallInfo *call, long long now);

/**
 * \brief Update metadata for an ongoing D-STAR call.
 *
 * @param call: updated call metadata (e.g. slow-data text or header recovery).
 * @param now: current system tick, ms.
 */
void dstarStatus_callUpdate(const struct dstarCallInfo *call, long long now);

/**
 * \brief Record end of the active D-STAR call or hide a hanging call.
 *
 * @param now: current system tick, ms.
 * @param manualStop: true when ended/hidden by user skip action.
 */
void dstarStatus_callEnd(long long now, bool manualStop);

/**
 * \brief Request skipping/muting the active or hanging call (from UI).
 */
void dstarStatus_requestSkip(void);

/**
 * \brief Consume a pending skip request (called by OpMode_DSTAR).
 *
 * @return true if a skip was requested since the last call.
 */
bool dstarStatus_takeSkip(void);

/**
 * \brief Set a one-shot TX UR callsign override (cleared after one clean TX).
 *
 * @param ur: up to 8-character UR callsign/command (NULL or "" clears it).
 */
void dstarStatus_setOneShotUr(const char *ur);

/**
 * \brief Read the pending one-shot TX UR override, if any.
 *
 * @param out: 9-byte destination buffer (may be NULL).
 * @return true if a one-shot UR is currently set.
 */
bool dstarStatus_getOneShotUr(char out[9]);

/**
 * \brief Clear any pending one-shot TX UR override.
 */
void dstarStatus_clearOneShotUr(void);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_DSTAR_STATUS_H */
