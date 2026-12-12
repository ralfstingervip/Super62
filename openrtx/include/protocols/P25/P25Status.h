/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_P25_STATUS_H
#define OPENRTX_P25_STATUS_H

#include <stdbool.h>
#include <stdint.h>
#include "protocols/P25/P25Trunk.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Thread-safe P25 receiver and trunking status snapshot for UI and telemetry.
 * All shared state is guarded by an internal pthread_mutex_t; callers read a
 * consistent copy via p25_getStatus().
 */

#define P25_STATUS_RECENT  8
#define P25_STATUS_HANG_MS 3000 /**< Keep ended call shown this long, ms */
#define P25_MAX_LOCKOUTS   16   /**< Temporary RAM talkgroup lockout table */

/** Call metadata snapshot (matches P25Link's p25CallInfo fields) */
struct p25Call {
    uint16_t nac;
    uint16_t tgid;
    uint32_t dst;
    uint32_t src;
    uint8_t algId;
    uint16_t keyId;
    uint8_t mfid;
    bool ids;
    bool group;
    bool encrypted;
    bool emergency;
    bool lateEntry;
    bool nacKnown;
};

struct p25StatusCall {
    struct p25Call call;
    long long start;    /**< Tick the call started, ms */
    long long last;     /**< Tick it was last heard or ended, ms */
    uint32_t vcHz;      /**< Voice channel frequency, Hz (0 if unknown) */
    uint8_t missReason; /**< enum p25MissReason (0 = normal followed call) */
    bool active;        /**< Call currently active */
};

struct p25Filter {
    uint16_t nacFilter; /**< 0 = Any, else NAC + 1 (1..4096) */
    bool follow;        /**< Follow trunked voice grants */
    bool showEnc;       /**< Show encrypted calls muted instead of skipping */
    bool monitorAll;    /**< True = bypass allow-list and monitor all TGs */
};

struct p25Status {
    bool locked;
    bool nacKnown;
    uint16_t nac;
    struct p25StatusCall current;
    struct p25StatusCall recent[P25_STATUS_RECENT]; /**< Newest first */
    uint8_t nRecent;
    bool recentStopped; /**< Newest recent call was stopped on keypad */
    uint16_t symbolError; /**< Symbol error, % (0..999) */
    bool inverted;
    uint32_t goodFrames;
    uint32_t badFrames;
    uint32_t tunedHz;
    uint16_t heldTg; /**< 0 = none, else held talkgroup ID */
    /* Trunking telemetry */
    enum p25TrunkState trunkState;
    bool trunked;
    bool ccLocked;
    uint8_t ccQuality; /**< Rolling 1 s CC quality, 0..100% */
    uint32_t ccHz;
    uint32_t vcHz;
    uint32_t wacn;
    uint16_t sysId;
    uint8_t rfssId;
    uint8_t siteId;
    uint16_t patchMember;       /**< Active patch member TG for current call */
    struct p25GrantMiss lastMiss; /**< Most recent unfollowed trunk grant */
};

/**
 * Copy a thread-safe snapshot of the current P25 status.
 */
void p25_getStatus(struct p25Status *out);

/**
 * Return whether a P25 call is currently active (0-byte stack copy).
 */
bool p25Status_active(void);

/**
 * Return whether a P25 call is currently active or within hangtime
 * (0-byte stack copy).
 */
bool p25Status_callShown(long long now);

/**
 * Return the number of stored recent P25 calls (0-byte stack copy).
 */
uint8_t p25Status_recentCount(void);

/**
 * Return the call to display: active call if on, else the most recent ended
 * call within P25_STATUS_HANG_MS (unless manually stopped), else NULL.
 * Returned pointer points into status.
 */
const struct p25StatusCall *p25_shownCall(const struct p25Status *status,
                                          long long now);

/**
 * Reset receiver and trunking status for a new frequency or mode entry.
 * Preserves the recent call history.
 */
void p25Status_reset(uint32_t freqHz);

/**
 * Record a voice call start or metadata update (HDU / LC / ES).
 *
 * @param call: decoded call metadata.
 * @param newCall: true for a newly started call (e.g. HDU), false for update.
 * @param now: current tick, ms.
 * @return true if the call passes filters and has not been manually stopped.
 */
bool p25Status_onCall(const struct p25Call *call, bool newCall, long long now);

/**
 * Record natural call termination (TDU / TDULC / voice loss).
 */
void p25Status_onTdu(long long now);

/**
 * Manually stop/skip the active or hanging call (e.g. RED key).
 * Moves an active call to recent[] and marks it hidden until it ends.
 *
 * @return true if a call or active VC grant was stopped/hidden.
 */
bool p25Status_stopCall(long long now);

/**
 * Return the count of manual call stops (monotonically increasing).
 */
uint32_t p25Status_stops(void);

/**
 * Set or clear talkgroup hold (0 = clear hold).
 */
void p25Status_holdTg(uint16_t tgid);

/**
 * Return the currently held talkgroup ID (0 = none).
 */
uint16_t p25Status_heldTg(void);

/**
 * Update P25 NAC, trunk follow, and encrypted-call filter settings.
 *
 * @param nacFilter: 0 = Any, else NAC + 1 (1..4096).
 * @param follow: true to follow trunked voice grants.
 * @param showEnc: true to display encrypted calls muted instead of skipping.
 */
void p25Status_setFilter(uint16_t nacFilter, bool follow, bool showEnc);

/**
 * Set whether to monitor all talkgroups (bypassing the P25X allow-list).
 */
void p25Status_setMonitorAll(bool monitorAll);

/**
 * Toggle a talkgroup in the 16-entry RAM lockout list.
 * @return true if tgid is now locked out, false if removed.
 */
bool p25Status_lockoutToggle(uint16_t tgid);

/**
 * Return true if tgid is in the temporary RAM lockout list.
 */
bool p25Status_isLockedOut(uint16_t tgid);

/**
 * Return the number of talkgroups in the temporary RAM lockout list.
 */
uint8_t p25Status_lockoutCount(void);

/**
 * Clear all temporary RAM talkgroup lockouts.
 */
void p25Status_clearLockouts(void);

/**
 * Return the first active patch member TG for supergroup sg (0 if none).
 */
uint16_t p25Status_patchMember(uint16_t sg);

/**
 * Copy the current filter settings atomically.
 */
void p25Status_getFilter(struct p25Filter *out);

/**
 * Check whether a call passes the current NAC and encryption settings.
 */
bool p25Status_wanted(const struct p25Call *call);

/**
 * Snapshot trunking engine telemetry into the P25 status.
 */
void p25Status_setTrunk(const struct p25Trunk *t, long long nowMs);

/**
 * Update Layer 1/2 demodulator and link statistics.
 */
void p25Status_setLinkStats(bool locked, bool nacKnown, uint16_t nac,
                            float symbolError, bool inverted,
                            uint32_t goodFrames, uint32_t badFrames);

/**
 * Return a short display name for a P25 ALGID ("ACC", "AES", "DES", "3DES",
 * "ADP", "ENC", or "CLR" for unencrypted 0x80).
 */
const char *p25Status_algName(uint8_t algId);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_P25_STATUS_H */
