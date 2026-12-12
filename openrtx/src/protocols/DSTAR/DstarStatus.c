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
#include "protocols/DSTAR/DstarStatus.h"

/* Place large status + recent history in PSRAM on targets that define it.
 * PSRAM is NOLOAD (not zeroed at boot), so statusInited in .bss guards the
 * first access under statusMutex. */
#ifdef CONFIG_DSTAR_SECTION
#define DSTAR_MEMORY __attribute__((section(CONFIG_DSTAR_SECTION)))
#else
#define DSTAR_MEMORY
#endif

static pthread_mutex_t statusMutex = PTHREAD_MUTEX_INITIALIZER;
static struct dstarStatus status DSTAR_MEMORY;
static bool statusInited;
static bool callStopped;
static bool skipRequested;
static char oneShotUr[9];

static void ensureInitLocked(void)
{
    if (!statusInited) {
        memset(&status, 0, sizeof(status));
        statusInited = true;
    }
}

static void addRecentLocked(const struct dstarStatusCall *c)
{
    struct dstarStatusCall e = *c;

    e.active = false;
    e.call.active = false;

    /* Replace an earlier entry for the same MY and UR callsigns */
    if (e.call.my[0] != '\0') {
        for (uint8_t i = 0u; i < status.nRecent; i++) {
            const struct dstarCallInfo *o = &status.recent[i].call;
            if (o->my[0] != '\0' && strcmp(o->my, e.call.my) == 0
                && strcmp(o->ur, e.call.ur) == 0) {
                memmove(&status.recent[i], &status.recent[i + 1u],
                        (size_t)(status.nRecent - i - 1u)
                            * sizeof(status.recent[0]));
                status.nRecent--;
                break;
            }
        }
    }

    if (status.nRecent == DSTAR_STATUS_RECENT)
        status.nRecent--;

    memmove(&status.recent[1], &status.recent[0],
            (size_t)status.nRecent * sizeof(status.recent[0]));
    status.recent[0] = e;
    status.nRecent++;
    status.recentStopped = false;
}

void dstarStatus_get(struct dstarStatus *out)
{
    if (out == NULL)
        return;

    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();
    *out = status;
    pthread_mutex_unlock(&statusMutex);
}

bool dstarStatus_active(void)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();
    bool active = status.callActive;
    pthread_mutex_unlock(&statusMutex);
    return active;
}

uint8_t dstarStatus_recentCount(void)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();
    uint8_t n = status.nRecent;
    pthread_mutex_unlock(&statusMutex);
    return n;
}

bool dstarStatus_recent(uint8_t index, struct dstarStatusCall *out)
{
    if (out == NULL)
        return false;

    bool ok = false;
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();
    if (index < status.nRecent) {
        *out = status.recent[index];
        ok = true;
    }
    pthread_mutex_unlock(&statusMutex);
    return ok;
}

bool dstarStatus_callStopped(void)
{
    pthread_mutex_lock(&statusMutex);
    bool stopped = callStopped;
    pthread_mutex_unlock(&statusMutex);
    return stopped;
}

const struct dstarStatusCall *dstarStatus_shownCall(
    const struct dstarStatus *s, long long now)
{
    if (s == NULL)
        return NULL;
    if (s->current.active)
        return &s->current;
    if (s->nRecent > 0u && !s->recentStopped
        && (now - s->recent[0].last) < DSTAR_STATUS_HANG_MS)
        return &s->recent[0];
    return NULL;
}

void dstarStatus_reset(uint32_t tunedHz)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();

    status.lock       = false;
    status.callActive = false;
    status.inverted   = false;
    status.symErr     = 0u;
    status.good       = 0u;
    status.bad        = 0u;
    status.tunedHz    = tunedHz;
    memset(&status.current, 0, sizeof(status.current));
    if (status.nRecent > DSTAR_STATUS_RECENT)
        status.nRecent = DSTAR_STATUS_RECENT;
    callStopped   = false;
    skipRequested = false;

    pthread_mutex_unlock(&statusMutex);
}

void dstarStatus_clear(void)
{
    pthread_mutex_lock(&statusMutex);
    memset(&status, 0, sizeof(status));
    statusInited  = true;
    callStopped   = false;
    skipRequested = false;
    pthread_mutex_unlock(&statusMutex);
}

void dstarStatus_signal(bool locked, uint16_t symErr, bool inverted,
                        uint32_t good, uint32_t bad)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();

    status.lock     = locked;
    status.symErr   = (symErr > 999u) ? 999u : symErr;
    status.inverted = inverted;
    status.good     = good;
    status.bad      = bad;

    pthread_mutex_unlock(&statusMutex);
}

void dstarStatus_callStart(const struct dstarCallInfo *call, long long now)
{
    if (call == NULL)
        return;

    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();

    struct dstarStatusCall *s = &status.current;
    if (s->active) {
        s->last        = now;
        s->active      = false;
        s->call.active = false;
        addRecentLocked(s);
    }

    s->call        = *call;
    s->call.active = true;
    s->start       = now;
    s->last        = now;
    s->active      = true;
    status.callActive = true;
    callStopped       = false;
    skipRequested     = false;

    pthread_mutex_unlock(&statusMutex);
}

void dstarStatus_callUpdate(const struct dstarCallInfo *call, long long now)
{
    if (call == NULL)
        return;

    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();

    if (callStopped) {
        pthread_mutex_unlock(&statusMutex);
        return;
    }

    struct dstarStatusCall *s = &status.current;
    if (!s->active)
        s->start = now;
    s->call           = *call;
    s->call.active    = true;
    s->last           = now;
    s->active         = true;
    status.callActive = true;

    pthread_mutex_unlock(&statusMutex);
}

void dstarStatus_callEnd(long long now, bool manualStop)
{
    pthread_mutex_lock(&statusMutex);
    ensureInitLocked();

    struct dstarStatusCall *s = &status.current;
    if (s->active) {
        s->last           = now;
        s->active         = false;
        s->call.active    = false;
        status.callActive = false;
        addRecentLocked(s);
        if (manualStop) {
            status.recentStopped = true;
            callStopped          = true;
            skipRequested        = true;
        } else {
            callStopped   = false;
            skipRequested = false;
        }
    } else if (manualStop && status.nRecent > 0u && !status.recentStopped
               && (now - status.recent[0].last) < DSTAR_STATUS_HANG_MS) {
        status.recentStopped = true;
    } else if (!manualStop) {
        callStopped   = false;
        skipRequested = false;
    }

    pthread_mutex_unlock(&statusMutex);
}

void dstarStatus_requestSkip(void)
{
    pthread_mutex_lock(&statusMutex);
    skipRequested = true;
    pthread_mutex_unlock(&statusMutex);
}

bool dstarStatus_takeSkip(void)
{
    pthread_mutex_lock(&statusMutex);
    bool took     = skipRequested;
    skipRequested = false;
    pthread_mutex_unlock(&statusMutex);
    return took;
}

void dstarStatus_setOneShotUr(const char *ur)
{
    pthread_mutex_lock(&statusMutex);
    memset(oneShotUr, 0, sizeof(oneShotUr));
    if (ur != NULL) {
        size_t n = 0u;
        while (n < 8u && ur[n] != '\0') {
            oneShotUr[n] = ur[n];
            n++;
        }
        oneShotUr[n] = '\0';
    }
    pthread_mutex_unlock(&statusMutex);
}

bool dstarStatus_getOneShotUr(char out[9])
{
    pthread_mutex_lock(&statusMutex);
    bool set = (oneShotUr[0] != '\0');
    if (out != NULL)
        memcpy(out, oneShotUr, sizeof(oneShotUr));
    pthread_mutex_unlock(&statusMutex);
    return set;
}

void dstarStatus_clearOneShotUr(void)
{
    pthread_mutex_lock(&statusMutex);
    oneShotUr[0] = '\0';
    pthread_mutex_unlock(&statusMutex);
}
