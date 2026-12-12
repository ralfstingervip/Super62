/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_P25_TRUNK_H
#define OPENRTX_P25_TRUNK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * P25 Phase 1 FDMA trunking engine (receive only), hardware-agnostic.
 *
 * Parses single-block TSBKs and alternate multi-block trunking (AMBT) PDUs,
 * learns the 16-entry IDEN band plan, discovers secondary and adjacent
 * control channels, tracks rolling 1 s control channel quality, evaluates
 * group and unit-to-unit voice grants against hold/allow/block/patch/skip
 * rules, and drives CC <-> VC retuning without any platform dependencies.
 */

#define P25_TRUNK_MAX_BANDS     4
#define P25_TRUNK_IDEN_COUNT    16
#define P25_TRUNK_MAX_CCS       16
#define P25_TRUNK_MAX_NEIGHBORS 8
#define P25_TRUNK_MAX_PATCHES   8
#define P25_TRUNK_MAX_SKIPS     8
#define P25_TRUNK_QUAL_BUCKETS  10 /**< 10 x 100 ms = 1000 ms window */

/* Timing thresholds, ms */
#define P25_TRUNK_CC_HUNT_MS      1000
#define P25_TRUNK_CC_LOST_MS      1500
#define P25_TRUNK_VC_ACQUIRE_MS   1000
#define P25_TRUNK_VC_LOSS_MS      1200
#define P25_TRUNK_HANG_MS         1500
#define P25_TRUNK_ENC_SKIP_MS     5000
#define P25_TRUNK_MANUAL_SKIP_MS  4000
#define P25_TRUNK_ACQ_SKIP_MS     1500
#define P25_TRUNK_PATCH_EXPIRY_MS 60000
#define P25_TRUNK_LOW_QUAL_PCT    50u
#define P25_TRUNK_LOW_QUAL_MS     10000

/** Reason a trunked voice channel grant was not followed */
enum p25MissReason {
    P25_MISS_NONE = 0,
    P25_MISS_NOIDEN,    /**< Channel's IDEN band plan entry not yet learned */
    P25_MISS_BAND,      /**< Resolved frequency outside radio RX bands */
    P25_MISS_TDMA,      /**< Phase 2 TDMA grant (cannot decode) */
    P25_MISS_ENC,       /**< Encrypted grant skipped (!showEnc) */
    P25_MISS_NOFOLLOW,  /**< Trunk grant following disabled */
    P25_MISS_FILTER,    /**< Rejected by allow/block/hold/UU filter */
};

/** Most recent dropped/unfollowed trunked voice grant */
struct p25GrantMiss {
    enum p25MissReason reason;
    bool isGroup;
    bool encrypted;
    bool emergency;
    uint16_t ch;
    uint16_t tgid;
    uint32_t dst;
    uint32_t src;
    uint32_t freqHz;    /**< Computed frequency if IDEN known, else 0 */
    long long tickMs;
};

/** Valid receive frequency range, Hz */
struct p25Band {
    uint32_t minHz;
    uint32_t maxHz;
};

/** Trunking state machine states */
enum p25TrunkState {
    P25_TRUNK_CONV = 0,   /**< Conventional / initial on homeHz */
    P25_TRUNK_CC_HUNT,    /**< Cycling site + learned CC candidates */
    P25_TRUNK_CC_LOCK,    /**< Decoding TSBKs on active CC */
    P25_TRUNK_VC_ACQUIRE, /**< Retuned to VC, waiting for voice sync */
    P25_TRUNK_VC_ACTIVE,  /**< Receiving voice frames on VC */
    P25_TRUNK_CC_RETURN   /**< Returning to CC after call or skip */
};

/** Action returned to the radio mode after feeding an event or tick */
struct p25TrunkAction {
    bool retune;
    uint32_t targetHz;
    bool toVc;
    bool toCc;
    const char *reason;
};

/** Single entry of the 16-entry P25 IDEN band plan table */
struct p25IdenEntry {
    bool valid;
    uint32_t baseHz;
    uint32_t spacingHz;
    int32_t txOffsetHz;
    uint8_t tdmaSlots;
    uint8_t chanType;
};

/** Adjacent site entry learned from ADJ_STS_BCST (0x3C) */
struct p25Neighbor {
    bool valid;
    uint16_t sysId;
    uint8_t rfssId;
    uint8_t siteId;
    uint16_t ch;
    uint32_t ccHz;
    uint8_t srvClass;
};

/** Active patch supergroup mapping (member -> supergroup) */
struct p25PatchEntry {
    bool valid;
    uint16_t supergroup;
    uint16_t member;
    long long expiresAt;
};

/** Temporary skip entry keyed on (isGroup, id) */
struct p25SkipEntry {
    bool valid;
    bool isGroup;
    uint32_t id;
    long long skipUntil;
    uint32_t cooldownMs;
};

/** Active or candidate voice channel grant */
struct p25Grant {
    bool valid;
    bool isGroup;
    bool emergency;
    bool encrypted;
    uint8_t opts;
    uint8_t prio;
    uint16_t ch;
    uint16_t tgid;
    uint32_t dst;
    uint32_t src;
    uint32_t freqHz;
};

/** 100 ms bucket for rolling 1 s CC quality calculation */
struct p25QualBucket {
    bool used;
    long long bucketId;
    uint16_t good;
    uint16_t bad;
};

/**
 * Optional talkgroup filter callbacks.
 *
 * If allowTg is NULL, all talkgroups are accepted (wildcard).
 * If blockTg is non-NULL and returns true, the talkgroup is rejected even
 * when wildcard or allowTg would accept it.
 */
typedef bool (*p25TrunkAllowFn)(uint16_t tgid, uint8_t *prio, void *ctx);
typedef bool (*p25TrunkBlockFn)(uint16_t tgid, void *ctx);

struct p25Trunk {
    enum p25TrunkState state;
    bool trunked;
    bool ccLocked;
    bool hasTsbk;
    bool followEnabled;
    bool showEnc;

    uint32_t homeHz;
    uint32_t ccHz;
    uint32_t vcHz;

    /* Valid RX frequency bands */
    struct p25Band bands[P25_TRUNK_MAX_BANDS];
    uint8_t nBands;

    /* Control channel list (configured site CCs + learned SCCB/ADJ CCs) */
    uint32_t ccList[P25_TRUNK_MAX_CCS];
    uint8_t nCcs;
    uint8_t nSiteCcs;
    uint8_t ccIdx;

    /* Site identity */
    uint32_t wacn;
    uint16_t sysId;
    uint8_t rfssId;
    uint8_t siteId;
    uint16_t ccCh;
    uint8_t srvClass;

    /* Tables */
    struct p25IdenEntry iden[P25_TRUNK_IDEN_COUNT];
    struct p25Neighbor neighbors[P25_TRUNK_MAX_NEIGHBORS];
    struct p25PatchEntry patches[P25_TRUNK_MAX_PATCHES];
    struct p25SkipEntry skips[P25_TRUNK_MAX_SKIPS];
    uint8_t neighborNext;

    /* Rolling 1 s CC quality */
    struct p25QualBucket qual[P25_TRUNK_QUAL_BUCKETS];
    uint8_t ccQualityPct;
    long long lowQualSinceMs;

    /* Filter, hold & tuning */
    uint16_t heldTg;
    uint32_t hangMs;
    bool emergAny;
    bool followUu;
    p25TrunkAllowFn allowTg;
    p25TrunkBlockFn blockTg;
    void *filterCtx;

    /* Active voice grant and timing */
    struct p25Grant activeGrant;
    struct p25GrantMiss lastMiss;
    long long stateSinceMs;
    long long lastTsbkMs;
    long long lastVoiceMs;

    /* Post-call hangtime (armed only on natural call end) */
    bool hangActive;
    long long hangUntilMs;
    bool lastCallIsGroup;
    uint32_t lastCallId;
    uint8_t lastCallPrio;

    /* Telemetry counters */
    uint32_t tsbkGood;
    uint32_t tsbkBad;
    uint32_t encGrantsSkipped;
};

/**
 * Initialize or reset trunking state for a new home frequency.
 * Clears IDEN table, neighbors, learned CCs, patches, and skips, and loads
 * default VHF (137-174 MHz) and UHF (400-480 MHz) receive bands.
 */
void p25Trunk_init(struct p25Trunk *t, uint32_t homeHz);

/**
 * Configure valid receive frequency bands (up to P25_TRUNK_MAX_BANDS).
 */
void p25Trunk_setBands(struct p25Trunk *t, const struct p25Band *bands,
                       uint8_t nBands);

/**
 * Configure a site's multi-CC hunt list (preserving ccList[] while hunting
 * on the same site). If more than one CC is supplied, starts in CC hunt.
 */
void p25Trunk_setSiteCcs(struct p25Trunk *t, const uint32_t *ccs, uint8_t nCcs);

/**
 * Install optional talkgroup allow/block filter callbacks.
 */
void p25Trunk_setFilter(struct p25Trunk *t, p25TrunkAllowFn allowTg,
                        p25TrunkBlockFn blockTg, void *ctx);

/**
 * Configure trunk follow and encrypted-call handling options.
 */
void p25Trunk_setOptions(struct p25Trunk *t, bool followEnabled, bool showEnc);

/**
 * Configure trunking hang time, emergency bypass, and unit-to-unit follow.
 */
void p25Trunk_setTuning(struct p25Trunk *t, uint32_t hangMs, bool emergAny,
                        bool followUu);

/**
 * Set or clear talkgroup hold (0 = no hold).
 */
void p25Trunk_setHoldTg(struct p25Trunk *t, uint16_t tgid);

/**
 * Resolve a 16-bit P25 channel number to Hz, distinguishing NOIDEN, BAND,
 * and TDMA while still writing the computed frequency to *outHz when IDEN
 * is known.
 *
 * @return P25_MISS_NONE if followable FDMA and in band, else miss reason.
 */
enum p25MissReason p25Trunk_resolveChan(const struct p25Trunk *t, uint16_t ch,
                                        uint32_t *outHz, bool *outTdma);

/**
 * Resolve a 16-bit P25 channel number to Hz using the learned IDEN table.
 * Computes in 64-bit arithmetic and checks configured bands before casting
 * to uint32_t. Sets *outTdma to true for multi-slot TDMA channels.
 *
 * @return true if the IDEN entry is valid and the frequency is in band.
 */
bool p25Trunk_chanToFreq(const struct p25Trunk *t, uint16_t ch, uint32_t *outHz,
                         bool *outTdma);

/**
 * Feed a CRC-verified 12-byte TSBK decoded on the control channel.
 */
struct p25TrunkAction p25Trunk_onTsbk(struct p25Trunk *t,
                                      const uint8_t tsbk[12], long long nowMs);

/**
 * Record a failed TSBK decode for rolling 1 s CC quality tracking.
 */
void p25Trunk_onTsbkBad(struct p25Trunk *t, long long nowMs);

/**
 * Feed a CRC-verified AMBT PDU (header + 1..3 data blocks).
 */
struct p25TrunkAction p25Trunk_onMbt(struct p25Trunk *t,
                                     const uint8_t mbtHdr[12],
                                     const uint8_t *mbtData, uint8_t mbtBlocks,
                                     long long nowMs);

/**
 * Notify that valid P25 voice framing (HDU/LDU1/LDU2) was received on VC.
 */
struct p25TrunkAction p25Trunk_onVoice(struct p25Trunk *t, long long nowMs);

/**
 * Notify that TDU or TDULC (natural call end) was received on VC.
 */
struct p25TrunkAction p25Trunk_onTdu(struct p25Trunk *t, long long nowMs);

/**
 * Notify that encryption was discovered on the active voice channel.
 * When !showEnc, adds the call to temp-skip (5000 ms) and returns to CC
 * without arming post-call hangtime.
 */
struct p25TrunkAction p25Trunk_onVoiceEnc(struct p25Trunk *t, long long nowMs);

/**
 * Manually skip the active voice call (e.g. RED key).
 * Adds the call to temp-skip (4000 ms) and returns to CC without arming
 * post-call hangtime.
 */
struct p25TrunkAction p25Trunk_onManualSkip(struct p25Trunk *t,
                                            long long nowMs);

/**
 * Return true if a decoded VC talkgroup matches the active grant (including
 * active patch supergroup/member mappings).
 */
bool p25Trunk_tgMatchesGrant(const struct p25Trunk *t, uint16_t tgid,
                             long long nowMs);

/**
 * Notify that the active VC is carrying a different talkgroup than granted.
 * Returns to CC immediately without arming post-call hangtime.
 */
struct p25TrunkAction p25Trunk_onVoiceMismatch(struct p25Trunk *t,
                                               long long nowMs);

/**
 * Return the first active patch member TG for supergroup sg (0 if none).
 */
uint16_t p25Trunk_patchMember(const struct p25Trunk *t, uint16_t sg,
                              long long nowMs);

/**
 * Notify that the radio completed returning to CC (transitions CC_RETURN
 * to CC_LOCK immediately; also happens automatically on next TSBK or tick).
 */
void p25Trunk_ccReturned(struct p25Trunk *t, long long nowMs);

/**
 * Advance timers (CC hunt dwell, CC loss, VC acquire/loss, expiries).
 */
struct p25TrunkAction p25Trunk_tick(struct p25Trunk *t, long long nowMs);

/**
 * Return the rolling 1 s CC quality percentage (0..100).
 */
uint8_t p25Trunk_ccQuality(const struct p25Trunk *t, long long nowMs);

/**
 * Return the frequency the receiver should currently be tuned to, Hz.
 */
uint32_t p25Trunk_targetHz(const struct p25Trunk *t);

/**
 * Return true when acquiring or receiving a voice channel grant.
 */
bool p25Trunk_isVoice(const struct p25Trunk *t);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_P25_TRUNK_H */
