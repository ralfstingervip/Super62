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
#include "protocols/YSF/YsfStatus.h"

/* Place large status + recent history in PSRAM on targets that define it.
 * PSRAM is NOLOAD (not zeroed at boot), so statusInited in .bss guards the
 * first access under statusMutex. */
#ifdef CONFIG_YSF_SECTION
#define YSF_MEMORY __attribute__((section(CONFIG_YSF_SECTION)))
#else
#define YSF_MEMORY
#endif

static pthread_mutex_t statusMutex = PTHREAD_MUTEX_INITIALIZER;
static struct ysfStatus status YSF_MEMORY;
static bool statusInited;
static struct ysfFilter filter = { 0u };
static bool callStopped;
static bool skipRequested;

static void ensureInitLocked(void)
{
    if (!statusInited) {
        memset(&status, 0, sizeof(status));
        statusInited = true;
    }
}

static void addRecentLocked(const struct ysfStatusCall *c)
{
    struct ysfStatusCall e = *c;

    e.active = false;
    e.call.active = false;

    /* Replace an earlier entry for the same source callsign and DG-ID */
    if (e.call.src[0] != '\0') {
        for (uint8_t i = 0u; i < status.nRecent; i++) {
            const struct ysfCallInfo *o = &status.recent[i].call;
            if (o->src[0] != '\0' && strcmp(o->src, e.call.src) == 0
                && o->dgId == e.call.dgId) {
                memmove(&status.recent[i], &status.recent[i + 1u],
                        (status.nRecent - i - 1u) * sizeof(status.recent[0]));
                status.nRecent--;
                break;
            }
        }
    }

    if (status.nRecent == YSF_STATUS_RECENT)
        status.nRecent--;

    memmove(&status.recent[1], &status.recent[0],
            status.nRecent * sizeof(status.recent[0]));
    status.recent[0] = e;
    status.nRecent++;
    status.recentStopped = false;
}

void ysf_getStatus(struct ysfStatus *out)
{
    if (out == NULL)
        return;

    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();
    *out = status;
    pthread_mutex_unlock(&statusMutex);
}

bool ysf_statusActive(void)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();
    bool active = status.current.active;
    pthread_mutex_unlock(&statusMutex);
    return active;
}

uint8_t ysf_statusRecentCount(void)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();
    uint8_t n = status.nRecent;
    pthread_mutex_unlock(&statusMutex);
    return n;
}

bool ysf_statusCallStopped(void)
{
    pthread_mutex_lock(&statusMutex);
    bool stopped = callStopped;
    pthread_mutex_unlock(&statusMutex);
    return stopped;
}

const struct ysfStatusCall *ysf_shownCall(const struct ysfStatus *s,
                                          long long now)
{
    if (s == NULL)
        return NULL;
    if (s->current.active)
        return &s->current;
    if (s->nRecent > 0u && !s->recentStopped
        && (now - s->recent[0].last) < YSF_STATUS_HANG_MS)
        return &s->recent[0];
    return NULL;
}

void ysf_statusReset(uint32_t tunedHz)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();

    status.locked = false;
    status.lastDgId = 0u;
    status.lastDt = 0u;
    memset(&status.current, 0, sizeof(status.current));
    if (status.nRecent > YSF_STATUS_RECENT)
        status.nRecent = YSF_STATUS_RECENT;
    status.symbolError = 0u;
    status.inverted = false;
    status.goodFrames = 0u;
    status.badFrames = 0u;
    status.tunedHz = tunedHz;
    callStopped = false;
    skipRequested = false;

    pthread_mutex_unlock(&statusMutex);
}

void ysf_statusSignal(bool locked, uint16_t symbolError, bool inverted,
                      uint32_t goodFrames, uint32_t badFrames)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();

    status.locked = locked;
    status.symbolError = (symbolError > 999u) ? 999u : symbolError;
    status.inverted = inverted;
    status.goodFrames = goodFrames;
    status.badFrames = badFrames;

    pthread_mutex_unlock(&statusMutex);
}

void ysf_statusFich(uint8_t dgId, uint8_t dt)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();

    status.lastDgId = dgId;
    status.lastDt = dt;

    pthread_mutex_unlock(&statusMutex);
}

void ysf_statusCallStart(const struct ysfCallInfo *call, long long now)
{
    if (call == NULL)
        return;

    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();

    struct ysfStatusCall *s = &status.current;
    if (s->active) {
        s->last = now;
        s->active = false;
        s->call.active = false;
        addRecentLocked(s);
    }

    s->call = *call;
    s->call.active = true;
    s->start = now;
    s->last = now;
    s->active = true;
    status.lastDgId = call->dgId;
    status.lastDt = call->dt;
    callStopped = false;
    skipRequested = false;

    pthread_mutex_unlock(&statusMutex);
}

void ysf_statusCallUpdate(const struct ysfCallInfo *call, long long now)
{
    if (call == NULL)
        return;

    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();

    if (callStopped) {
        pthread_mutex_unlock(&statusMutex);
        return;
    }

    struct ysfStatusCall *s = &status.current;
    if (!s->active)
        s->start = now;
    s->call = *call;
    s->call.active = true;
    s->last = now;
    s->active = true;
    status.lastDgId = call->dgId;
    status.lastDt = call->dt;

    pthread_mutex_unlock(&statusMutex);
}

void ysf_statusCallEnd(long long now, bool manualStop)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();

    struct ysfStatusCall *s = &status.current;
    if (s->active) {
        s->last = now;
        s->active = false;
        s->call.active = false;
        addRecentLocked(s);
        if (manualStop) {
            status.recentStopped = true;
            callStopped = true;
            skipRequested = true;
        } else {
            callStopped = false;
            skipRequested = false;
        }
    } else if (manualStop && status.nRecent > 0u && !status.recentStopped
               && (now - status.recent[0].last) < YSF_STATUS_HANG_MS) {
        status.recentStopped = true;
    } else if (!manualStop) {
        callStopped = false;
        skipRequested = false;
    }

    pthread_mutex_unlock(&statusMutex);
}

void ysf_setFilter(const struct ysfFilter *f)
{
    if (f == NULL)
        return;

    pthread_mutex_lock(&statusMutex);
    filter.dgIdFilter = (f->dgIdFilter <= 99u) ? f->dgIdFilter : 0u;
    pthread_mutex_unlock(&statusMutex);
}

void ysf_getFilter(struct ysfFilter *out)
{
    if (out == NULL)
        return;

    pthread_mutex_lock(&statusMutex);
    *out = filter;
    pthread_mutex_unlock(&statusMutex);
}

void ysf_requestSkip(void)
{
    pthread_mutex_lock(&statusMutex);
    skipRequested = true;
    pthread_mutex_unlock(&statusMutex);
}

bool ysf_takeSkip(void)
{
    pthread_mutex_lock(&statusMutex);
    bool took = skipRequested;
    skipRequested = false;
    pthread_mutex_unlock(&statusMutex);
    return took;
}
