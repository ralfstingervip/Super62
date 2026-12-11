/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <pthread.h>
#include <stddef.h>
#include <string.h>
#if defined(__has_include)
#if __has_include("hwconfig.h")
#include "hwconfig.h"
#endif
#endif
#include "protocols/P25/P25Status.h"

/* Place large status + recent history in PSRAM on targets that define it.
 * PSRAM is NOLOAD (not zeroed at boot), so statusInited in .bss guards the
 * first access under statusMutex. */
#ifdef CONFIG_P25_SECTION
#define P25_MEMORY __attribute__((section(CONFIG_P25_SECTION)))
#else
#define P25_MEMORY
#endif

static pthread_mutex_t statusMutex = PTHREAD_MUTEX_INITIALIZER;
static struct p25Status status P25_MEMORY;
static bool statusInited;
static struct p25Filter filter = { 0u, true, false };
static bool stopped;
static bool filtered;
static uint32_t stops;

static void ensureInitLocked(void)
{
    if (!statusInited) {
        memset(&status, 0, sizeof(status));
        statusInited = true;
    }
}

static bool wantedLocked(const struct p25Call *c)
{
    if (c == NULL)
        return false;
    if (filter.nacFilter != 0u && c->nacKnown
        && c->nac != (uint16_t)(filter.nacFilter - 1u))
        return false;
    if (!filter.showEnc && c->encrypted)
        return false;
    return true;
}

static void addRecentLocked(const struct p25StatusCall *c)
{
    struct p25StatusCall e = *c;

    e.active = false;
    /* Replace an earlier entry for the same talkgroup/unit pair */
    for (uint8_t i = 0; i < status.nRecent; i++) {
        const struct p25Call *o = &status.recent[i].call;
        if (o->ids && e.call.ids && o->group == e.call.group
            && o->tgid == e.call.tgid && o->dst == e.call.dst
            && o->src == e.call.src) {
            memmove(&status.recent[i], &status.recent[i + 1],
                    (status.nRecent - i - 1u) * sizeof(status.recent[0]));
            status.nRecent--;
            break;
        }
    }
    if (status.nRecent == P25_STATUS_RECENT)
        status.nRecent--;
    memmove(&status.recent[1], &status.recent[0],
            status.nRecent * sizeof(status.recent[0]));
    status.recent[0] = e;
    status.nRecent++;
    status.recentStopped = false;
}

void p25_getStatus(struct p25Status *out)
{
    if (out == NULL)
        return;

    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();
    *out = status;
    pthread_mutex_unlock(&statusMutex);
}

bool p25Status_active(void)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();
    bool active = status.current.active;
    pthread_mutex_unlock(&statusMutex);
    return active;
}

bool p25Status_callShown(long long now)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();
    bool shown = (p25_shownCall(&status, now) != NULL);
    pthread_mutex_unlock(&statusMutex);
    return shown;
}

uint8_t p25Status_recentCount(void)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();
    uint8_t n = status.nRecent;
    pthread_mutex_unlock(&statusMutex);
    return n;
}

const struct p25StatusCall *p25_shownCall(const struct p25Status *s,
                                          long long now)
{
    if (s == NULL)
        return NULL;
    if (s->current.active)
        return &s->current;
    if (s->nRecent > 0u && !s->recentStopped
        && now - s->recent[0].last < P25_STATUS_HANG_MS)
        return &s->recent[0];
    return NULL;
}

void p25Status_reset(uint32_t freqHz)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();
    struct p25StatusCall recent[P25_STATUS_RECENT];
    uint8_t nRecent = status.nRecent;
    if (nRecent > P25_STATUS_RECENT)
        nRecent = P25_STATUS_RECENT;
    memcpy(recent, status.recent, sizeof(recent));
    memset(&status, 0, sizeof(status));
    memcpy(status.recent, recent, sizeof(recent));
    status.nRecent = nRecent;
    status.recentStopped = true;
    status.tunedHz = freqHz;
    stopped = false;
    filtered = false;
    pthread_mutex_unlock(&statusMutex);
}

bool p25Status_onCall(const struct p25Call *call, bool newCall, long long now)
{
    if (call == NULL)
        return false;

    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();

    if (call->nacKnown) {
        status.nacKnown = true;
        status.nac = call->nac & 0x0FFFu;
    }

    struct p25StatusCall *s = &status.current;

    if (stopped) {
        if (newCall) {
            stopped = false;
        } else {
            pthread_mutex_unlock(&statusMutex);
            return false;
        }
    }

    if (!wantedLocked(call)) {
        filtered = true;
        s->active = false;
        pthread_mutex_unlock(&statusMutex);
        return false;
    }

    filtered = false;
    if (newCall || !s->active) {
        if (s->active) {
            s->last = now;
            s->active = false;
            addRecentLocked(s);
        }
        s->call = *call;
        s->start = now;
    } else if (call->ids || !s->call.ids) {
        s->call = *call;
    } else {
        /* Preserve known IDs on partial metadata update (e.g. LDU2 ES) */
        s->call.algId = call->algId;
        s->call.keyId = call->keyId;
        s->call.encrypted = s->call.encrypted || call->encrypted;
        if (call->nacKnown) {
            s->call.nacKnown = true;
            s->call.nac = call->nac;
        }
    }
    s->last = now;
    s->active = true;

    pthread_mutex_unlock(&statusMutex);
    return true;
}

void p25Status_onTdu(long long now)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();
    stopped = false;
    filtered = false;
    if (status.current.active) {
        status.current.last = now;
        status.current.active = false;
        addRecentLocked(&status.current);
    }
    pthread_mutex_unlock(&statusMutex);
}

bool p25Status_stopCall(long long now)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();

    struct p25StatusCall *s = &status.current;
    bool didStop = false;

    if (s->active) {
        stopped = true;
        stops++;
        s->last = now;
        s->active = false;
        addRecentLocked(s);
        status.recentStopped = true;
        didStop = true;
    } else if (status.vcHz != 0u) {
        /* Stopping while still in VC_ACQUIRE */
        stopped = true;
        stops++;
        didStop = true;
    } else if (status.nRecent > 0u && !status.recentStopped
               && now - status.recent[0].last < P25_STATUS_HANG_MS) {
        status.recentStopped = true;
        didStop = true;
    }

    pthread_mutex_unlock(&statusMutex);
    return didStop;
}

uint32_t p25Status_stops(void)
{
    pthread_mutex_lock(&statusMutex);
    uint32_t n = stops;
    pthread_mutex_unlock(&statusMutex);
    return n;
}

void p25Status_holdTg(uint16_t tgid)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();
    status.heldTg = tgid;
    pthread_mutex_unlock(&statusMutex);
}

uint16_t p25Status_heldTg(void)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();
    uint16_t tg = status.heldTg;
    pthread_mutex_unlock(&statusMutex);
    return tg;
}

void p25Status_setFilter(uint16_t nacFilter, bool follow, bool showEnc)
{
    pthread_mutex_lock(&statusMutex);
    filter.nacFilter = (nacFilter <= 4096u) ? nacFilter : 0u;
    filter.follow = follow;
    filter.showEnc = showEnc;
    pthread_mutex_unlock(&statusMutex);
}

void p25Status_getFilter(struct p25Filter *out)
{
    if (out == NULL)
        return;

    pthread_mutex_lock(&statusMutex);
    *out = filter;
    pthread_mutex_unlock(&statusMutex);
}

bool p25Status_wanted(const struct p25Call *call)
{
    pthread_mutex_lock(&statusMutex);
    bool ok = wantedLocked(call);
    pthread_mutex_unlock(&statusMutex);
    return ok;
}

void p25Status_setTrunk(const struct p25Trunk *t, long long nowMs)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();

    if (t == NULL) {
        status.trunkState = P25_TRUNK_CONV;
        status.trunked = false;
        status.ccLocked = false;
        status.ccQuality = 0u;
        status.ccHz = 0u;
        status.vcHz = 0u;
        status.wacn = 0u;
        status.sysId = 0u;
        status.rfssId = 0u;
        status.siteId = 0u;
    } else {
#ifdef CONFIG_P25_TRUNK
        status.trunkState = t->state;
        status.trunked = t->trunked;
        status.ccLocked = t->ccLocked;
        status.ccQuality = p25Trunk_ccQuality(t, nowMs);
        status.tunedHz = p25Trunk_targetHz(t);
        status.ccHz = t->ccHz;
        status.vcHz = t->vcHz;
        status.wacn = t->wacn;
        status.sysId = t->sysId;
        status.rfssId = t->rfssId;
        status.siteId = t->siteId;
#else
        (void)t;
        (void)nowMs;
#endif
    }

    pthread_mutex_unlock(&statusMutex);
}

void p25Status_setLinkStats(bool locked, bool nacKnown, uint16_t nac,
                            float symbolError, bool inverted,
                            uint32_t goodFrames, uint32_t badFrames)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();

    status.locked = locked;
    if (nacKnown) {
        status.nacKnown = true;
        status.nac = nac & 0x0FFFu;
    }
    float pct = symbolError * 100.0f;
    if (pct < 0.0f)
        pct = 0.0f;
    if (pct > 999.0f)
        pct = 999.0f;
    status.symbolError = (uint16_t)pct;
    status.inverted = inverted;
    status.goodFrames = goodFrames;
    status.badFrames = badFrames;

    pthread_mutex_unlock(&statusMutex);
}

const char *p25Status_algName(uint8_t algId)
{
    switch (algId) {
        case 0x00u:
            return "ACC";
        case 0x80u:
            return "CLR";
        case 0x81u:
        case 0x9Fu:
            return "DES";
        case 0x82u:
        case 0x83u:
            return "3DES";
        case 0x84u:
        case 0x85u:
            return "AES";
        case 0xAAu:
            return "ADP";
        default:
            return "ENC";
    }
}
