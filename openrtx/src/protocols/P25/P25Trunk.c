/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "protocols/P25/P25Trunk.h"

/* Frequency match tolerance for CC/VC deduplication, Hz */
#define SAME_HZ 500u

/* Default VHF / UHF RX bands (overridable via p25Trunk_setBands) */
#define DEFAULT_VHF_MIN_HZ 137000000u
#define DEFAULT_VHF_MAX_HZ 174000000u
#define DEFAULT_UHF_MIN_HZ 400000000u
#define DEFAULT_UHF_MAX_HZ 480000000u

/* Standard MFIDs */
#define MFID_STD    0x00u
#define MFID_MOTO   0x90u
#define MFID_HARRIS 0xA4u

/* TSBK / AMBT opcodes */
#define OP_GRP_V_CH_GRANT          0x00u
#define OP_MOT_GRG_ADD             0x00u
#define OP_MOT_GRG_DEL             0x01u
#define OP_GRP_V_CH_GRANT_UPDT     0x02u
#define OP_MOT_GRP_V_CH_GRANT      0x02u
#define OP_GRP_V_CH_GRANT_UPDT_EXP 0x03u
#define OP_MOT_GRP_V_CH_GRANT_UPDT 0x03u
#define OP_UU_V_CH_GRANT           0x04u
#define OP_UU_V_CH_GRANT_UPDT      0x06u
#define OP_MOT_IDEN_UP_X2          0x0Du
#define OP_SCCB_EXP                0x29u
#define OP_HARRIS_GRG_EXENC_CMD    0x30u
#define OP_IDEN_UP_TDMA            0x33u
#define OP_IDEN_UP_VU              0x34u
#define OP_SCCB                    0x39u
#define OP_RFSS_STS_BCST           0x3Au
#define OP_NET_STS_BCST            0x3Bu
#define OP_ADJ_STS_BCST            0x3Cu
#define OP_IDEN_UP                 0x3Du

/* Service option bits */
#define SVC_OPT_EMERGENCY 0x80u
#define SVC_OPT_ENCRYPTED 0x40u

static uint16_t readU16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint32_t readU24(const uint8_t *p)
{
    return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
}

static uint32_t readU32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
           | ((uint32_t)p[2] << 8) | p[3];
}

static bool sameHz(uint32_t a, uint32_t b)
{
    uint32_t diff = (a > b) ? (a - b) : (b - a);
    return diff <= SAME_HZ;
}

static struct p25TrunkAction noAction(void)
{
    struct p25TrunkAction a;
    memset(&a, 0, sizeof(a));
    return a;
}

static struct p25TrunkAction makeAction(uint32_t targetHz, bool toVc, bool toCc,
                                        const char *reason)
{
    struct p25TrunkAction a;
    a.retune = true;
    a.targetHz = targetHz;
    a.toVc = toVc;
    a.toCc = toCc;
    a.reason = reason;
    return a;
}

static bool inBands64(const struct p25Trunk *t, uint64_t hz)
{
    for (uint8_t i = 0; i < t->nBands && i < P25_TRUNK_MAX_BANDS; i++) {
        if (hz >= (uint64_t)t->bands[i].minHz
            && hz <= (uint64_t)t->bands[i].maxHz)
            return true;
    }
    return false;
}

static void addCcCandidate(struct p25Trunk *t, uint32_t hz)
{
    if (hz == 0u || !inBands64(t, (uint64_t)hz))
        return;
    for (uint8_t i = 0; i < t->nCcs; i++) {
        if (sameHz(t->ccList[i], hz))
            return;
    }
    if (t->nCcs < P25_TRUNK_MAX_CCS)
        t->ccList[t->nCcs++] = hz;
}

static void recordQuality(struct p25Trunk *t, bool good, long long nowMs)
{
    long long bucketId = nowMs / 100;
    size_t idx = (size_t)((uint64_t)bucketId % P25_TRUNK_QUAL_BUCKETS);
    struct p25QualBucket *b = &t->qual[idx];

    if (!b->used || b->bucketId != bucketId) {
        b->used = true;
        b->bucketId = bucketId;
        b->good = 0;
        b->bad = 0;
    }
    if (good) {
        if (b->good < UINT16_MAX)
            b->good++;
        t->tsbkGood++;
    } else {
        if (b->bad < UINT16_MAX)
            b->bad++;
        t->tsbkBad++;
    }
    t->ccQualityPct = p25Trunk_ccQuality(t, nowMs);
}

static void expirePatches(struct p25Trunk *t, long long nowMs)
{
    for (uint8_t i = 0; i < P25_TRUNK_MAX_PATCHES; i++) {
        if (t->patches[i].valid && nowMs >= t->patches[i].expiresAt)
            t->patches[i].valid = false;
    }
}

static void patchAdd(struct p25Trunk *t, uint16_t sg, uint16_t member,
                     long long nowMs)
{
    if (sg == 0u || member == 0u || sg == member)
        return;

    int freeIdx = -1;
    int oldestIdx = 0;
    for (uint8_t i = 0; i < P25_TRUNK_MAX_PATCHES; i++) {
        struct p25PatchEntry *p = &t->patches[i];
        if (p->valid && p->supergroup == sg && p->member == member) {
            p->expiresAt = nowMs + P25_TRUNK_PATCH_EXPIRY_MS;
            return;
        }
        if (!p->valid || nowMs >= p->expiresAt) {
            if (freeIdx < 0)
                freeIdx = (int)i;
        } else if (p->expiresAt < t->patches[oldestIdx].expiresAt) {
            oldestIdx = (int)i;
        }
    }

    int slot = (freeIdx >= 0) ? freeIdx : oldestIdx;
    t->patches[slot].valid = true;
    t->patches[slot].supergroup = sg;
    t->patches[slot].member = member;
    t->patches[slot].expiresAt = nowMs + P25_TRUNK_PATCH_EXPIRY_MS;
}

static void patchDel(struct p25Trunk *t, uint16_t sg, uint16_t member)
{
    for (uint8_t i = 0; i < P25_TRUNK_MAX_PATCHES; i++) {
        struct p25PatchEntry *p = &t->patches[i];
        if (!p->valid)
            continue;
        if (p->supergroup == sg && (member == 0u || p->member == member))
            p->valid = false;
    }
}

static bool patchMatchesTg(const struct p25Trunk *t, uint16_t grantTg,
                           uint16_t targetTg, long long nowMs)
{
    if (grantTg == targetTg)
        return true;
    for (uint8_t i = 0; i < P25_TRUNK_MAX_PATCHES; i++) {
        const struct p25PatchEntry *p = &t->patches[i];
        if (!p->valid || nowMs >= p->expiresAt)
            continue;
        if ((p->supergroup == grantTg && p->member == targetTg)
            || (p->member == grantTg && p->supergroup == targetTg))
            return true;
    }
    return false;
}

static void expireSkips(struct p25Trunk *t, long long nowMs)
{
    for (uint8_t i = 0; i < P25_TRUNK_MAX_SKIPS; i++) {
        if (t->skips[i].valid && nowMs >= t->skips[i].skipUntil)
            t->skips[i].valid = false;
    }
}

static void skipAdd(struct p25Trunk *t, bool isGroup, uint32_t id,
                    uint32_t cooldownMs, long long nowMs)
{
    if (id == 0u)
        return;

    int freeIdx = -1;
    int earliestIdx = 0;
    for (uint8_t i = 0; i < P25_TRUNK_MAX_SKIPS; i++) {
        struct p25SkipEntry *s = &t->skips[i];
        if (s->valid && s->isGroup == isGroup && s->id == id) {
            s->skipUntil = nowMs + (long long)cooldownMs;
            s->cooldownMs = cooldownMs;
            return;
        }
        if (!s->valid || nowMs >= s->skipUntil) {
            if (freeIdx < 0)
                freeIdx = (int)i;
        } else if (s->skipUntil < t->skips[earliestIdx].skipUntil) {
            earliestIdx = (int)i;
        }
    }

    int slot = (freeIdx >= 0) ? freeIdx : earliestIdx;
    t->skips[slot].valid = true;
    t->skips[slot].isGroup = isGroup;
    t->skips[slot].id = id;
    t->skips[slot].skipUntil = nowMs + (long long)cooldownMs;
    t->skips[slot].cooldownMs = cooldownMs;
}

static bool skipCheckAndRefresh(struct p25Trunk *t, bool isGroup, uint32_t id,
                                long long nowMs)
{
    for (uint8_t i = 0; i < P25_TRUNK_MAX_SKIPS; i++) {
        struct p25SkipEntry *s = &t->skips[i];
        if (!s->valid)
            continue;
        if (nowMs >= s->skipUntil) {
            s->valid = false;
            continue;
        }
        if (s->isGroup == isGroup && s->id == id) {
            s->skipUntil = nowMs + (long long)s->cooldownMs;
            return true;
        }
    }
    return false;
}

static void recordNeighbor(struct p25Trunk *t, uint16_t sysId, uint8_t rfssId,
                           uint8_t siteId, uint16_t ch, uint8_t srvClass)
{
    uint32_t hz = 0u;
    bool tdma = false;
    if (p25Trunk_chanToFreq(t, ch, &hz, &tdma) && !tdma) {
        if (t->sysId == 0u || sysId == t->sysId)
            addCcCandidate(t, hz);
    } else {
        hz = 0u;
    }

    int slot = -1;
    for (uint8_t i = 0; i < P25_TRUNK_MAX_NEIGHBORS; i++) {
        if (t->neighbors[i].valid && t->neighbors[i].rfssId == rfssId
            && t->neighbors[i].siteId == siteId) {
            slot = (int)i;
            break;
        }
        if (!t->neighbors[i].valid && slot < 0)
            slot = (int)i;
    }
    if (slot < 0) {
        slot = (int)(t->neighborNext % P25_TRUNK_MAX_NEIGHBORS);
        t->neighborNext = (uint8_t)((t->neighborNext + 1u)
                                    % P25_TRUNK_MAX_NEIGHBORS);
    }

    t->neighbors[slot].valid = true;
    t->neighbors[slot].sysId = sysId;
    t->neighbors[slot].rfssId = rfssId;
    t->neighbors[slot].siteId = siteId;
    t->neighbors[slot].ch = ch;
    t->neighbors[slot].ccHz = hz;
    t->neighbors[slot].srvClass = srvClass;
}

static void resolvePendingNeighbors(struct p25Trunk *t, uint8_t idenId)
{
    for (uint8_t i = 0; i < P25_TRUNK_MAX_NEIGHBORS; i++) {
        struct p25Neighbor *n = &t->neighbors[i];
        if (!n->valid || n->ccHz != 0u)
            continue;
        if (((n->ch >> 12) & 0x0Fu) != idenId)
            continue;
        uint32_t hz = 0u;
        bool tdma = false;
        if (p25Trunk_chanToFreq(t, n->ch, &hz, &tdma) && !tdma) {
            n->ccHz = hz;
            if (t->sysId == 0u || n->sysId == t->sysId)
                addCcCandidate(t, hz);
        }
    }
}

static void parseIden(struct p25Trunk *t, const uint8_t b[12], uint8_t op,
                      uint8_t mfid)
{
    uint8_t id = (uint8_t)((b[2] >> 4) & 0x0Fu);
    uint8_t chanType = (uint8_t)(b[2] & 0x0Fu);
    uint16_t spacingRaw = (uint16_t)(((uint16_t)(b[4] & 0x03u) << 8) | b[5]);
    uint32_t baseRaw = readU32(b + 6);
    uint64_t baseHz64 = (uint64_t)baseRaw * 5ULL;
    uint32_t spacingHz = (uint32_t)spacingRaw * 125u;

    if (baseHz64 == 0ULL || baseHz64 > (uint64_t)UINT32_MAX || spacingHz == 0u)
        return;

    int64_t txOff = 0;
    if (op == OP_IDEN_UP && mfid == MFID_STD) {
        bool pos = ((b[3] >> 2) & 1u) != 0u;
        uint32_t mag = (((uint32_t)b[3] & 0x03u) << 6) | (b[4] >> 2);
        txOff = (int64_t)mag * 250000LL;
        if (!pos)
            txOff = -txOff;
    } else {
        bool pos = ((b[3] >> 7) & 1u) != 0u;
        uint32_t mag = (((uint32_t)b[3] & 0x7Fu) << 6) | (b[4] >> 2);
        if (mag != 0x1FFFu) {
            txOff = (int64_t)mag * (int64_t)spacingHz;
            if (!pos)
                txOff = -txOff;
        }
    }

    if (txOff > (int64_t)INT32_MAX)
        txOff = (int64_t)INT32_MAX;
    if (txOff < (int64_t)INT32_MIN)
        txOff = (int64_t)INT32_MIN;

    uint8_t slots = 1u;
    if (op == OP_IDEN_UP_TDMA && mfid == MFID_STD) {
        if (chanType == 3u || chanType == 5u)
            slots = 2u;
        else if (chanType == 4u)
            slots = 4u;
        else
            slots = 1u;
    } else if (op == OP_MOT_IDEN_UP_X2 && mfid == MFID_MOTO) {
        slots = 2u;
    }

    struct p25IdenEntry *e = &t->iden[id];
    e->valid = true;
    e->baseHz = (uint32_t)baseHz64;
    e->spacingHz = spacingHz;
    e->txOffsetHz = (int32_t)txOff;
    e->tdmaSlots = slots;
    e->chanType = chanType;

    resolvePendingNeighbors(t, id);
}

static bool checkAllowTg(const struct p25Trunk *t, uint16_t tgid,
                         uint8_t *outPrio, long long nowMs)
{
    uint8_t bestPrio = 0u;

    if (t->allowTg == NULL) {
        *outPrio = 0u;
        return true;
    }
    if (t->allowTg(tgid, &bestPrio, t->filterCtx)) {
        *outPrio = bestPrio;
        return true;
    }

    /* Check active patch members if tgid is a supergroup */
    bool matched = false;
    for (uint8_t i = 0; i < P25_TRUNK_MAX_PATCHES; i++) {
        const struct p25PatchEntry *p = &t->patches[i];
        if (!p->valid || nowMs >= p->expiresAt || p->supergroup != tgid)
            continue;
        if (t->blockTg != NULL && t->blockTg(p->member, t->filterCtx))
            continue;
        uint8_t mPrio = 0u;
        if (t->allowTg(p->member, &mPrio, t->filterCtx)) {
            if (!matched || mPrio > bestPrio)
                bestPrio = mPrio;
            matched = true;
        }
    }
    if (matched)
        *outPrio = bestPrio;
    return matched;
}

static void recordMiss(struct p25Trunk *t, enum p25MissReason reason,
                       bool isGroup, bool encrypted, bool emergency,
                       uint16_t ch, uint16_t tgid, uint32_t dst, uint32_t src,
                       uint32_t freqHz, long long nowMs)
{
    t->lastMiss.reason = reason;
    t->lastMiss.isGroup = isGroup;
    t->lastMiss.encrypted = encrypted;
    t->lastMiss.emergency = emergency;
    t->lastMiss.ch = ch;
    t->lastMiss.tgid = tgid;
    t->lastMiss.dst = dst;
    t->lastMiss.src = src;
    t->lastMiss.freqHz = freqHz;
    t->lastMiss.tickMs = nowMs;
}

static bool evalGrantCandidate(struct p25Trunk *t, bool isGroup, uint16_t ch,
                               uint16_t tgid, uint32_t dst, uint32_t src,
                               uint8_t opts, long long nowMs,
                               struct p25Grant *out)
{
    memset(out, 0, sizeof(*out));

    uint32_t id = isGroup ? (uint32_t)tgid : dst;
    if (id == 0u)
        return false;

    bool emergency = (opts & SVC_OPT_EMERGENCY) != 0u;
    bool encrypted = (opts & SVC_OPT_ENCRYPTED) != 0u;

    uint32_t freqHz = 0u;
    bool tdma = false;
    enum p25MissReason miss = p25Trunk_resolveChan(t, ch, &freqHz, &tdma);
    if (miss != P25_MISS_NONE) {
        recordMiss(t, miss, isGroup, encrypted, emergency, ch, tgid, dst, src,
                   freqHz, nowMs);
        return false;
    }
    if (sameHz(freqHz, t->ccHz))
        return false;

    /* Always refresh temp-skip cooldown on matching CC grant updates */
    if (skipCheckAndRefresh(t, isGroup, id, nowMs))
        return false;

    if (!t->followEnabled) {
        recordMiss(t, P25_MISS_NOFOLLOW, isGroup, encrypted, emergency, ch,
                   tgid, dst, src, freqHz, nowMs);
        return false;
    }

    uint8_t prio = 0u;
    bool emgBypass = t->emergAny && emergency;

    if (!isGroup) {
        if (!t->followUu && !emgBypass) {
            recordMiss(t, P25_MISS_FILTER, isGroup, encrypted, emergency, ch,
                       tgid, dst, src, freqHz, nowMs);
            return false;
        }
        /* Skip unit-to-unit grants when TG hold or allow-list is active */
        if (!emgBypass && (t->heldTg != 0u || t->allowTg != NULL)) {
            recordMiss(t, P25_MISS_FILTER, isGroup, encrypted, emergency, ch,
                       tgid, dst, src, freqHz, nowMs);
            return false;
        }
    } else {
        /* Explicit block always overrides wildcard and allow-list */
        if (t->blockTg != NULL && t->blockTg(tgid, t->filterCtx)) {
            recordMiss(t, P25_MISS_FILTER, isGroup, encrypted, emergency, ch,
                       tgid, dst, src, freqHz, nowMs);
            return false;
        }

        /* TG hold filter (matches held TG or its active patch) */
        if (t->heldTg != 0u && !emgBypass
            && !patchMatchesTg(t, tgid, t->heldTg, nowMs)) {
            recordMiss(t, P25_MISS_FILTER, isGroup, encrypted, emergency, ch,
                       tgid, dst, src, freqHz, nowMs);
            return false;
        }

        /* Allow-list / wildcard check */
        if (!checkAllowTg(t, tgid, &prio, nowMs) && !emgBypass) {
            recordMiss(t, P25_MISS_FILTER, isGroup, encrypted, emergency, ch,
                       tgid, dst, src, freqHz, nowMs);
            return false;
        }
    }

    /* Pre-filter encrypted grants on CC when !showEnc */
    if (!t->showEnc && encrypted) {
        t->encGrantsSkipped++;
        recordMiss(t, P25_MISS_ENC, isGroup, encrypted, emergency, ch, tgid,
                   dst, src, freqHz, nowMs);
        skipAdd(t, isGroup, id, P25_TRUNK_ENC_SKIP_MS, nowMs);
        return false;
    }

    /* Post-call hangtime filter */
    if (t->hangActive) {
        if (nowMs >= t->hangUntilMs) {
            t->hangActive = false;
        } else {
            bool sameCall = false;
            if (isGroup && t->lastCallIsGroup)
                sameCall = patchMatchesTg(t, tgid, (uint16_t)t->lastCallId,
                                          nowMs);
            else if (!isGroup && !t->lastCallIsGroup)
                sameCall = (id == t->lastCallId);

            if (!sameCall && !emergency && prio <= t->lastCallPrio)
                return false;
        }
    }

    out->valid = true;
    out->isGroup = isGroup;
    out->emergency = emergency;
    out->encrypted = encrypted;
    out->opts = opts;
    out->prio = prio;
    out->ch = ch;
    out->tgid = tgid;
    out->dst = dst;
    out->src = src;
    out->freqHz = freqHz;
    return true;
}

static struct p25TrunkAction followGrant(struct p25Trunk *t,
                                         const struct p25Grant *g,
                                         long long nowMs)
{
    t->activeGrant = *g;
    t->vcHz = g->freqHz;
    t->state = P25_TRUNK_VC_ACQUIRE;
    t->stateSinceMs = nowMs;
    t->lastVoiceMs = nowMs;
    t->hangActive = false;
    return makeAction(g->freqHz, true, false,
                      g->isGroup ? "group grant" : "uu grant");
}

static struct p25TrunkAction returnToCc(struct p25Trunk *t, long long nowMs,
                                        bool armHang, const char *reason)
{
    if (armHang && t->activeGrant.valid && t->hangMs > 0u) {
        t->lastCallIsGroup = t->activeGrant.isGroup;
        t->lastCallId = t->activeGrant.isGroup ? (uint32_t)t->activeGrant.tgid :
                                                 t->activeGrant.dst;
        t->lastCallPrio = t->activeGrant.prio;
        t->hangActive = true;
        t->hangUntilMs = nowMs + (long long)t->hangMs;
    } else {
        t->hangActive = false;
        t->hangUntilMs = 0;
    }

    t->vcHz = 0u;
    t->activeGrant.valid = false;
    t->state = P25_TRUNK_CC_RETURN;
    t->stateSinceMs = nowMs;
    t->lastTsbkMs = nowMs;
    t->lowQualSinceMs = -1;

    uint32_t target = (t->ccHz != 0u) ? t->ccHz : t->homeHz;
    return makeAction(target, false, true, reason);
}

static bool enterCcLock(struct p25Trunk *t, long long nowMs)
{
    if (t->state == P25_TRUNK_VC_ACQUIRE || t->state == P25_TRUNK_VC_ACTIVE)
        return false;

    if (t->ccHz == 0u)
        t->ccHz = t->homeHz;
    addCcCandidate(t, t->ccHz);

    if (t->state != P25_TRUNK_CC_LOCK) {
        t->state = P25_TRUNK_CC_LOCK;
        t->stateSinceMs = nowMs;
        t->lowQualSinceMs = -1;
    }
    t->trunked = true;
    t->ccLocked = true;
    t->hasTsbk = true;
    t->lastTsbkMs = nowMs;
    return true;
}

static void addChanAsCc(struct p25Trunk *t, uint16_t ch)
{
    if (ch == 0u || ch == 0xFFFFu)
        return;
    uint32_t hz = 0u;
    bool tdma = false;
    if (p25Trunk_chanToFreq(t, ch, &hz, &tdma) && !tdma)
        addCcCandidate(t, hz);
}

void p25Trunk_init(struct p25Trunk *t, uint32_t homeHz)
{
    if (t == NULL)
        return;

    memset(t, 0, sizeof(*t));
    t->bands[0].minHz = DEFAULT_VHF_MIN_HZ;
    t->bands[0].maxHz = DEFAULT_VHF_MAX_HZ;
    t->bands[1].minHz = DEFAULT_UHF_MIN_HZ;
    t->bands[1].maxHz = DEFAULT_UHF_MAX_HZ;
    t->nBands = 2u;

    t->followEnabled = true;
    t->showEnc = false;
    t->hangMs = P25_TRUNK_HANG_MS;
    t->emergAny = false;
    t->followUu = true;
    t->lowQualSinceMs = -1;
    t->state = P25_TRUNK_CONV;
    t->homeHz = homeHz;
    t->ccHz = homeHz;

    if (homeHz != 0u) {
        t->ccList[0] = homeHz;
        t->nCcs = 1u;
        t->nSiteCcs = 1u;
    }
}

void p25Trunk_setBands(struct p25Trunk *t, const struct p25Band *bands,
                       uint8_t nBands)
{
    if (t == NULL)
        return;

    t->nBands = 0u;
    if (bands == NULL || nBands == 0u)
        return;

    for (uint8_t i = 0; i < nBands && t->nBands < P25_TRUNK_MAX_BANDS; i++) {
        if (bands[i].maxHz > 0u && bands[i].minHz <= bands[i].maxHz)
            t->bands[t->nBands++] = bands[i];
    }
}

void p25Trunk_setSiteCcs(struct p25Trunk *t, const uint32_t *ccs, uint8_t nCcs)
{
    if (t == NULL || ccs == NULL || nCcs == 0u)
        return;

    t->nCcs = 0u;
    t->nSiteCcs = 0u;
    t->ccIdx = 0u;

    for (uint8_t i = 0; i < nCcs && t->nCcs < P25_TRUNK_MAX_CCS; i++) {
        if (ccs[i] == 0u)
            continue;
        bool dup = false;
        for (uint8_t j = 0; j < t->nCcs; j++) {
            if (sameHz(t->ccList[j], ccs[i])) {
                dup = true;
                break;
            }
        }
        if (!dup)
            t->ccList[t->nCcs++] = ccs[i];
    }

    t->nSiteCcs = t->nCcs;
    if (t->nCcs > 0u) {
        t->homeHz = t->ccList[0];
        t->ccHz = t->ccList[0];
    }
    if (t->nCcs > 1u) {
        t->state = P25_TRUNK_CC_HUNT;
        t->ccLocked = false;
        t->stateSinceMs = -1;
    }
}

void p25Trunk_setFilter(struct p25Trunk *t, p25TrunkAllowFn allowTg,
                        p25TrunkBlockFn blockTg, void *ctx)
{
    if (t == NULL)
        return;
    t->allowTg = allowTg;
    t->blockTg = blockTg;
    t->filterCtx = ctx;
}

void p25Trunk_setOptions(struct p25Trunk *t, bool followEnabled, bool showEnc)
{
    if (t == NULL)
        return;
    t->followEnabled = followEnabled;
    t->showEnc = showEnc;
}

void p25Trunk_setTuning(struct p25Trunk *t, uint32_t hangMs, bool emergAny,
                        bool followUu)
{
    if (t == NULL)
        return;
    t->hangMs = hangMs;
    t->emergAny = emergAny;
    t->followUu = followUu;
}

void p25Trunk_setHoldTg(struct p25Trunk *t, uint16_t tgid)
{
    if (t == NULL)
        return;
    t->heldTg = tgid;
}

enum p25MissReason p25Trunk_resolveChan(const struct p25Trunk *t, uint16_t ch,
                                        uint32_t *outHz, bool *outTdma)
{
    if (outHz != NULL)
        *outHz = 0u;
    if (outTdma != NULL)
        *outTdma = false;
    if (t == NULL)
        return P25_MISS_NOIDEN;

    uint8_t id = (uint8_t)((ch >> 12) & 0x0Fu);
    uint16_t num = (uint16_t)(ch & 0x0FFFu);
    const struct p25IdenEntry *e = &t->iden[id];

    if (!e->valid)
        return P25_MISS_NOIDEN;

    bool tdma = (e->tdmaSlots > 1u);
    uint32_t slot = tdma ? (uint32_t)(num / e->tdmaSlots) : (uint32_t)num;
    uint64_t hz = (uint64_t)e->baseHz + (uint64_t)slot * (uint64_t)e->spacingHz;

    if (outTdma != NULL)
        *outTdma = tdma;
    if (outHz != NULL && hz <= (uint64_t)UINT32_MAX)
        *outHz = (uint32_t)hz;

    if (hz > (uint64_t)UINT32_MAX || !inBands64(t, hz))
        return P25_MISS_BAND;
    if (tdma)
        return P25_MISS_TDMA;
    return P25_MISS_NONE;
}

bool p25Trunk_chanToFreq(const struct p25Trunk *t, uint16_t ch, uint32_t *outHz,
                         bool *outTdma)
{
    uint32_t hz = 0u;
    bool tdma = false;
    enum p25MissReason r = p25Trunk_resolveChan(t, ch, &hz, &tdma);
    if (outTdma != NULL)
        *outTdma = tdma;
    if (r == P25_MISS_NONE || r == P25_MISS_TDMA) {
        if (outHz != NULL)
            *outHz = hz;
        return true;
    }
    if (outHz != NULL)
        *outHz = 0u;
    return false;
}

struct p25TrunkAction p25Trunk_onTsbk(struct p25Trunk *t,
                                      const uint8_t tsbk[12], long long nowMs)
{
    if (t == NULL || tsbk == NULL)
        return noAction();
    if (!enterCcLock(t, nowMs))
        return noAction();

    recordQuality(t, true, nowMs);
    expirePatches(t, nowMs);
    expireSkips(t, nowMs);

    uint8_t op = (uint8_t)(tsbk[0] & 0x3Fu);
    uint8_t mfid = tsbk[1];

    /* IDEN updates */
    if ((mfid == MFID_STD
         && (op == OP_IDEN_UP || op == OP_IDEN_UP_VU || op == OP_IDEN_UP_TDMA))
        || (mfid == MFID_MOTO && op == OP_MOT_IDEN_UP_X2)) {
        parseIden(t, tsbk, op, mfid);
        return noAction();
    }

    /* Motorola patch supergroups */
    if (mfid == MFID_MOTO && op == OP_MOT_GRG_ADD) {
        uint16_t sg = readU16(tsbk + 2);
        patchAdd(t, sg, readU16(tsbk + 4), nowMs);
        patchAdd(t, sg, readU16(tsbk + 6), nowMs);
        patchAdd(t, sg, readU16(tsbk + 8), nowMs);
        return noAction();
    }
    if (mfid == MFID_MOTO && op == OP_MOT_GRG_DEL) {
        uint16_t sg = readU16(tsbk + 2);
        uint16_t g1 = readU16(tsbk + 4);
        uint16_t g2 = readU16(tsbk + 6);
        uint16_t g3 = readU16(tsbk + 8);
        if (g1 == 0u && g2 == 0u && g3 == 0u) {
            patchDel(t, sg, 0u);
        } else {
            if (g1 != 0u)
                patchDel(t, sg, g1);
            if (g2 != 0u)
                patchDel(t, sg, g2);
            if (g3 != 0u)
                patchDel(t, sg, g3);
        }
        return noAction();
    }

    /* Harris patch supergroup (GRG_EXENC_CMD) */
    if (mfid == MFID_HARRIS && op == OP_HARRIS_GRG_EXENC_CMD) {
        uint8_t grgOpts = tsbk[2];
        uint16_t sg = readU16(tsbk + 3);
        if ((grgOpts & 0x40u) != 0u) {
            uint16_t g = readU16(tsbk + 8);
            if ((grgOpts & 0x20u) != 0u)
                patchAdd(t, sg, g, nowMs);
            else
                patchDel(t, sg, g);
        }
        return noAction();
    }

    /* Group voice channel grant (standard 0x00 or Motorola 0x02) */
    if ((mfid == MFID_STD && op == OP_GRP_V_CH_GRANT)
        || (mfid == MFID_MOTO && op == OP_MOT_GRP_V_CH_GRANT)) {
        uint8_t opts = tsbk[2];
        uint16_t ch = readU16(tsbk + 3);
        uint16_t tg = readU16(tsbk + 5);
        uint32_t rid = readU24(tsbk + 7);
        struct p25Grant g;
        if (evalGrantCandidate(t, true, ch, tg, (uint32_t)tg, rid, opts, nowMs,
                               &g))
            return followGrant(t, &g, nowMs);
        return noAction();
    }

    /* Group voice channel grant update (standard 0x02 or Motorola 0x03) */
    if ((mfid == MFID_STD && op == OP_GRP_V_CH_GRANT_UPDT)
        || (mfid == MFID_MOTO && op == OP_MOT_GRP_V_CH_GRANT_UPDT)) {
        uint16_t ch1 = readU16(tsbk + 2);
        uint16_t tg1 = readU16(tsbk + 4);
        uint16_t ch2 = readU16(tsbk + 6);
        uint16_t tg2 = readU16(tsbk + 8);
        struct p25Grant g1, g2;
        bool ok1 = evalGrantCandidate(t, true, ch1, tg1, (uint32_t)tg1, 0u, 0u,
                                      nowMs, &g1);
        bool ok2 = false;
        if (tg2 != 0u && !(ch2 == ch1 && tg2 == tg1)) {
            ok2 = evalGrantCandidate(t, true, ch2, tg2, (uint32_t)tg2, 0u, 0u,
                                     nowMs, &g2);
        }
        if (ok1 && ok2) {
            if (g2.prio > g1.prio)
                return followGrant(t, &g2, nowMs);
            return followGrant(t, &g1, nowMs);
        }
        if (ok1)
            return followGrant(t, &g1, nowMs);
        if (ok2)
            return followGrant(t, &g2, nowMs);
        return noAction();
    }

    if (mfid != MFID_STD)
        return noAction();

    switch (op) {
        case OP_GRP_V_CH_GRANT_UPDT_EXP: {
            uint8_t opts = tsbk[2];
            uint16_t ch = readU16(tsbk + 4);
            uint16_t tg = readU16(tsbk + 8);
            struct p25Grant g;
            if (evalGrantCandidate(t, true, ch, tg, (uint32_t)tg, 0u, opts,
                                   nowMs, &g))
                return followGrant(t, &g, nowMs);
            break;
        }

        case OP_UU_V_CH_GRANT:
        case OP_UU_V_CH_GRANT_UPDT: {
            uint16_t ch = readU16(tsbk + 2);
            uint32_t targetRid = readU24(tsbk + 4);
            uint32_t sourceRid = readU24(tsbk + 7);
            struct p25Grant g;
            if (evalGrantCandidate(t, false, ch, 0u, targetRid, sourceRid, 0u,
                                   nowMs, &g))
                return followGrant(t, &g, nowMs);
            break;
        }

        case OP_NET_STS_BCST: {
            t->wacn = ((uint32_t)tsbk[3] << 12) | ((uint32_t)tsbk[4] << 4)
                      | ((uint32_t)tsbk[5] >> 4);
            t->sysId = (uint16_t)(((uint16_t)(tsbk[5] & 0x0Fu) << 8) | tsbk[6]);
            t->ccCh = readU16(tsbk + 7);
            t->srvClass = tsbk[9];
            addChanAsCc(t, t->ccCh);
            break;
        }

        case OP_RFSS_STS_BCST: {
            t->sysId = (uint16_t)(((uint16_t)(tsbk[3] & 0x0Fu) << 8) | tsbk[4]);
            t->rfssId = tsbk[5];
            t->siteId = tsbk[6];
            t->ccCh = readU16(tsbk + 7);
            t->srvClass = tsbk[9];
            addChanAsCc(t, t->ccCh);
            break;
        }

        case OP_ADJ_STS_BCST: {
            /* Separate neighbor table: never overwrite current RFSS/Site */
            uint16_t nSys = (uint16_t)(((uint16_t)(tsbk[3] & 0x0Fu) << 8)
                                       | tsbk[4]);
            uint8_t nRfss = tsbk[5];
            uint8_t nSite = tsbk[6];
            uint16_t nCh = readU16(tsbk + 7);
            uint8_t nSrv = tsbk[9];
            recordNeighbor(t, nSys, nRfss, nSite, nCh, nSrv);
            break;
        }

        case OP_SCCB: {
            addChanAsCc(t, readU16(tsbk + 4));
            addChanAsCc(t, readU16(tsbk + 7));
            break;
        }

        case OP_SCCB_EXP: {
            /* Downlink Ch(T) ONLY at b[4..5]; never read uplink b[6..8] */
            addChanAsCc(t, readU16(tsbk + 4));
            break;
        }

        default:
            break;
    }

    return noAction();
}

void p25Trunk_onTsbkBad(struct p25Trunk *t, long long nowMs)
{
    if (t == NULL)
        return;
    if (t->state == P25_TRUNK_VC_ACQUIRE || t->state == P25_TRUNK_VC_ACTIVE)
        return;
    recordQuality(t, false, nowMs);
}

struct p25TrunkAction p25Trunk_onMbt(struct p25Trunk *t,
                                     const uint8_t mbtHdr[12],
                                     const uint8_t *mbtData, uint8_t mbtBlocks,
                                     long long nowMs)
{
    if (t == NULL || mbtHdr == NULL || mbtData == NULL || mbtBlocks == 0u)
        return noAction();
    if (!enterCcLock(t, nowMs))
        return noAction();

    recordQuality(t, true, nowMs);
    expirePatches(t, nowMs);
    expireSkips(t, nowMs);

    uint8_t mfid = mbtHdr[2];
    uint8_t op = (uint8_t)(mbtHdr[7] & 0x3Fu);
    if (mfid != MFID_STD)
        return noAction();

    switch (op) {
        case OP_GRP_V_CH_GRANT: {
            uint32_t rid = readU24(mbtHdr + 3);
            uint8_t opts = mbtHdr[8];
            uint16_t ch = readU16(mbtData + 0);
            uint16_t tg = readU16(mbtData + 4);
            struct p25Grant g;
            if (evalGrantCandidate(t, true, ch, tg, (uint32_t)tg, rid, opts,
                                   nowMs, &g))
                return followGrant(t, &g, nowMs);
            break;
        }

        case OP_RFSS_STS_BCST: {
            t->sysId = (uint16_t)(((uint16_t)(mbtHdr[4] & 0x0Fu) << 8)
                                  | mbtHdr[5]);
            t->rfssId = mbtData[0];
            t->siteId = mbtData[1];
            t->ccCh = readU16(mbtData + 2);
            t->srvClass = mbtData[6];
            addChanAsCc(t, t->ccCh);
            break;
        }

        case OP_NET_STS_BCST: {
            t->sysId = (uint16_t)(((uint16_t)(mbtHdr[4] & 0x0Fu) << 8)
                                  | mbtHdr[5]);
            t->wacn = ((uint32_t)mbtData[0] << 12) | ((uint32_t)mbtData[1] << 4)
                      | ((uint32_t)mbtData[2] >> 4);
            t->ccCh = readU16(mbtData + 3);
            t->srvClass = mbtData[7];
            addChanAsCc(t, t->ccCh);
            break;
        }

        case OP_ADJ_STS_BCST: {
            /* Separate neighbor table: never overwrite current RFSS/Site */
            uint16_t nSys = (uint16_t)(((uint16_t)(mbtHdr[4] & 0x0Fu) << 8)
                                       | mbtHdr[5]);
            uint8_t nRfss = mbtData[0];
            uint8_t nSite = mbtData[1];
            uint16_t nCh = readU16(mbtData + 2);
            uint8_t nSrv = mbtData[6];
            recordNeighbor(t, nSys, nRfss, nSite, nCh, nSrv);
            break;
        }

        default:
            break;
    }

    return noAction();
}

struct p25TrunkAction p25Trunk_onVoice(struct p25Trunk *t, long long nowMs)
{
    if (t == NULL)
        return noAction();

    if (t->state == P25_TRUNK_VC_ACQUIRE) {
        t->state = P25_TRUNK_VC_ACTIVE;
        t->stateSinceMs = nowMs;
        t->lastVoiceMs = nowMs;
    } else if (t->state == P25_TRUNK_VC_ACTIVE) {
        t->lastVoiceMs = nowMs;
    }

    return noAction();
}

struct p25TrunkAction p25Trunk_onTdu(struct p25Trunk *t, long long nowMs)
{
    if (t == NULL)
        return noAction();

    if (t->state == P25_TRUNK_VC_ACQUIRE || t->state == P25_TRUNK_VC_ACTIVE)
        return returnToCc(t, nowMs, true, "tdu");

    return noAction();
}

struct p25TrunkAction p25Trunk_onVoiceEnc(struct p25Trunk *t, long long nowMs)
{
    if (t == NULL)
        return noAction();

    if (t->state != P25_TRUNK_VC_ACQUIRE && t->state != P25_TRUNK_VC_ACTIVE)
        return noAction();

    t->activeGrant.encrypted = true;
    if (t->showEnc)
        return noAction();

    if (t->activeGrant.valid) {
        uint32_t id = t->activeGrant.isGroup ? (uint32_t)t->activeGrant.tgid :
                                               t->activeGrant.dst;
        skipAdd(t, t->activeGrant.isGroup, id, P25_TRUNK_ENC_SKIP_MS, nowMs);
    }
    /* Encrypted skip: do NOT arm post-call hangtime */
    return returnToCc(t, nowMs, false, "encrypted");
}

struct p25TrunkAction p25Trunk_onManualSkip(struct p25Trunk *t,
                                            long long nowMs)
{
    if (t == NULL)
        return noAction();

    if (t->state != P25_TRUNK_VC_ACQUIRE && t->state != P25_TRUNK_VC_ACTIVE)
        return noAction();

    if (t->activeGrant.valid) {
        uint32_t id = t->activeGrant.isGroup ? (uint32_t)t->activeGrant.tgid :
                                               t->activeGrant.dst;
        skipAdd(t, t->activeGrant.isGroup, id, P25_TRUNK_MANUAL_SKIP_MS, nowMs);
    }
    /* Manual skip: do NOT arm post-call hangtime */
    return returnToCc(t, nowMs, false, "manual skip");
}

bool p25Trunk_tgMatchesGrant(const struct p25Trunk *t, uint16_t tgid,
                             long long nowMs)
{
    if (t == NULL || !t->activeGrant.valid || !t->activeGrant.isGroup
        || tgid == 0u)
        return true;
    return patchMatchesTg(t, t->activeGrant.tgid, tgid, nowMs);
}

struct p25TrunkAction p25Trunk_onVoiceMismatch(struct p25Trunk *t,
                                               long long nowMs)
{
    if (t == NULL)
        return noAction();
    if (t->state != P25_TRUNK_VC_ACQUIRE && t->state != P25_TRUNK_VC_ACTIVE)
        return noAction();
    return returnToCc(t, nowMs, false, "vc tg mismatch");
}

uint16_t p25Trunk_patchMember(const struct p25Trunk *t, uint16_t sg,
                              long long nowMs)
{
    if (t == NULL || sg == 0u)
        return 0u;
    for (uint8_t i = 0; i < P25_TRUNK_MAX_PATCHES; i++) {
        const struct p25PatchEntry *p = &t->patches[i];
        if (p->valid && nowMs < p->expiresAt && p->supergroup == sg)
            return p->member;
    }
    return 0u;
}

void p25Trunk_ccReturned(struct p25Trunk *t, long long nowMs)
{
    if (t == NULL)
        return;

    if (t->state == P25_TRUNK_CC_RETURN) {
        t->state = P25_TRUNK_CC_LOCK;
        t->stateSinceMs = nowMs;
        t->lastTsbkMs = nowMs;
        t->lowQualSinceMs = -1;
    }
}

struct p25TrunkAction p25Trunk_tick(struct p25Trunk *t, long long nowMs)
{
    if (t == NULL)
        return noAction();

    expirePatches(t, nowMs);
    expireSkips(t, nowMs);
    if (t->hangActive && nowMs >= t->hangUntilMs)
        t->hangActive = false;

    if (t->state == P25_TRUNK_CC_RETURN) {
        t->state = P25_TRUNK_CC_LOCK;
        t->stateSinceMs = nowMs;
    }

    switch (t->state) {
        case P25_TRUNK_CONV:
            break;

        case P25_TRUNK_CC_HUNT:
            t->ccQualityPct = p25Trunk_ccQuality(t, nowMs);
            if (t->stateSinceMs < 0) {
                t->stateSinceMs = nowMs;
                break;
            }
            if (t->nCcs > 1u
                && nowMs - t->stateSinceMs >= P25_TRUNK_CC_HUNT_MS) {
                t->ccIdx = (uint8_t)((t->ccIdx + 1u) % t->nCcs);
                t->ccHz = t->ccList[t->ccIdx];
                t->stateSinceMs = nowMs;
                return makeAction(t->ccHz, false, true, "cc hunt");
            }
            break;

        case P25_TRUNK_CC_LOCK:
            t->ccQualityPct = p25Trunk_ccQuality(t, nowMs);
            if (t->hasTsbk && nowMs - t->lastTsbkMs >= P25_TRUNK_CC_LOST_MS) {
                t->ccLocked = false;
                t->lowQualSinceMs = -1;
                if (t->nCcs > 1u) {
                    t->state = P25_TRUNK_CC_HUNT;
                    t->ccIdx = (uint8_t)((t->ccIdx + 1u) % t->nCcs);
                    t->ccHz = t->ccList[t->ccIdx];
                    t->stateSinceMs = nowMs;
                    return makeAction(t->ccHz, false, true, "cc lost");
                }
            } else if (t->nCcs > 1u && t->hasTsbk
                       && t->ccQualityPct < P25_TRUNK_LOW_QUAL_PCT) {
                if (t->lowQualSinceMs < 0) {
                    t->lowQualSinceMs = nowMs;
                } else if (nowMs - t->lowQualSinceMs >= P25_TRUNK_LOW_QUAL_MS) {
                    t->lowQualSinceMs = -1;
                    t->ccLocked = false;
                    t->state = P25_TRUNK_CC_HUNT;
                    t->ccIdx = (uint8_t)((t->ccIdx + 1u) % t->nCcs);
                    t->ccHz = t->ccList[t->ccIdx];
                    t->stateSinceMs = nowMs;
                    return makeAction(t->ccHz, false, true, "cc low quality");
                }
            } else {
                t->lowQualSinceMs = -1;
            }
            break;

        case P25_TRUNK_VC_ACQUIRE:
            if (nowMs - t->stateSinceMs >= P25_TRUNK_VC_ACQUIRE_MS) {
                if (t->activeGrant.valid) {
                    uint32_t id = t->activeGrant.isGroup ?
                                      (uint32_t)t->activeGrant.tgid :
                                      t->activeGrant.dst;
                    skipAdd(t, t->activeGrant.isGroup, id,
                            P25_TRUNK_ACQ_SKIP_MS, nowMs);
                }
                /* VC_ACQUIRE timeout: do NOT arm post-call hangtime */
                return returnToCc(t, nowMs, false, "vc acquire timeout");
            }
            break;

        case P25_TRUNK_VC_ACTIVE:
            if (nowMs - t->lastVoiceMs >= P25_TRUNK_VC_LOSS_MS)
                return returnToCc(t, nowMs, true, "vc loss");
            break;

        case P25_TRUNK_CC_RETURN:
            break;
    }

    return noAction();
}

uint8_t p25Trunk_ccQuality(const struct p25Trunk *t, long long nowMs)
{
    if (t == NULL)
        return 0u;

    long long curBucket = nowMs / 100;
    long long minBucket = curBucket - (P25_TRUNK_QUAL_BUCKETS - 1);
    uint32_t good = 0u;
    uint32_t bad = 0u;

    for (size_t i = 0; i < P25_TRUNK_QUAL_BUCKETS; i++) {
        const struct p25QualBucket *b = &t->qual[i];
        if (!b->used)
            continue;
        if (b->bucketId >= minBucket && b->bucketId <= curBucket) {
            good += b->good;
            bad += b->bad;
        }
    }

    uint32_t total = good + bad;
    if (total == 0u)
        return 0u;

    uint32_t pct = (good * 100u + total / 2u) / total;
    return (uint8_t)((pct > 100u) ? 100u : pct);
}

uint32_t p25Trunk_targetHz(const struct p25Trunk *t)
{
    if (t == NULL)
        return 0u;
    if (p25Trunk_isVoice(t) && t->vcHz != 0u)
        return t->vcHz;
    return (t->ccHz != 0u) ? t->ccHz : t->homeHz;
}

bool p25Trunk_isVoice(const struct p25Trunk *t)
{
    if (t == NULL)
        return false;
    return t->state == P25_TRUNK_VC_ACQUIRE || t->state == P25_TRUNK_VC_ACTIVE;
}
