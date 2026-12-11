/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "protocols/DSTAR/DstarLink.h"

static void trimAscii(const uint8_t *in, size_t maxLen, char *out,
                      size_t outSize)
{
    size_t len = 0u;
    char tmp[32];

    if (out == NULL || outSize == 0u)
        return;

    memset(out, 0, outSize);
    if (in == NULL)
        return;

    size_t limit = maxLen;
    if (limit >= outSize)
        limit = outSize - 1u;
    if (limit > sizeof(tmp))
        limit = sizeof(tmp);

    for (size_t i = 0u; i < limit; i++) {
        uint8_t c = in[i];
        if (c == 0x00u)
            break;
        tmp[len++] = (c >= 0x20u && c <= 0x7Eu) ? (char)c : ' ';
    }

    while (len > 0u && tmp[len - 1u] == ' ')
        len--;

    size_t start = 0u;
    while (start < len && tmp[start] == ' ')
        start++;
    len -= start;

    if (len > 0u)
        memcpy(out, tmp + start, len);
    out[len] = '\0';
}

static void resetSlowData(struct dstarLink *l)
{
    l->slowPhase  = 0u;
    l->textMask   = 0u;
    l->slowHdrLen = 0u;
    memset(l->slowMini, 0, sizeof(l->slowMini));
    memset(l->textBuf, ' ', sizeof(l->textBuf));
    memset(l->slowHdr, 0, sizeof(l->slowHdr));
}

bool dstarLink_parseHeader(const uint8_t hdr41[DSTAR_HDR_BYTES],
                           struct dstarCallInfo *out)
{
    if (hdr41 == NULL || out == NULL)
        return false;

    if (!dstarFec_crc16Check(hdr41, DSTAR_HDR_BYTES))
        return false;

    out->flag1 = hdr41[0];
    out->flag2 = hdr41[1];
    out->flag3 = hdr41[2];
    trimAscii(hdr41 + 3u,  8u, out->rpt2, sizeof(out->rpt2));
    trimAscii(hdr41 + 11u, 8u, out->rpt1, sizeof(out->rpt1));
    trimAscii(hdr41 + 19u, 8u, out->ur,   sizeof(out->ur));
    trimAscii(hdr41 + 27u, 8u, out->my,   sizeof(out->my));
    trimAscii(hdr41 + 35u, 4u, out->my2,  sizeof(out->my2));
    return true;
}

static bool applyHeaderFields(struct dstarCallInfo *dst,
                              const struct dstarCallInfo *parsed)
{
    bool changed = false;

    if (dst->flag1 != parsed->flag1 || dst->flag2 != parsed->flag2
        || dst->flag3 != parsed->flag3) {
        dst->flag1 = parsed->flag1;
        dst->flag2 = parsed->flag2;
        dst->flag3 = parsed->flag3;
        changed = true;
    }
    if (strcmp(dst->my, parsed->my) != 0) {
        memcpy(dst->my, parsed->my, sizeof(dst->my));
        changed = true;
    }
    if (strcmp(dst->my2, parsed->my2) != 0) {
        memcpy(dst->my2, parsed->my2, sizeof(dst->my2));
        changed = true;
    }
    if (strcmp(dst->ur, parsed->ur) != 0) {
        memcpy(dst->ur, parsed->ur, sizeof(dst->ur));
        changed = true;
    }
    if (strcmp(dst->rpt1, parsed->rpt1) != 0) {
        memcpy(dst->rpt1, parsed->rpt1, sizeof(dst->rpt1));
        changed = true;
    }
    if (strcmp(dst->rpt2, parsed->rpt2) != 0) {
        memcpy(dst->rpt2, parsed->rpt2, sizeof(dst->rpt2));
        changed = true;
    }
    return changed;
}

static bool processSlowMiniPacket(struct dstarLink *l, const uint8_t mini[6])
{
    uint8_t type = mini[0];

    /* 0x40..0x43: 20-character slow-data text message (4 x 5 bytes) */
    if (type >= 0x40u && type <= 0x43u) {
        uint8_t part = (uint8_t)(type - 0x40u);
        memcpy(&l->textBuf[part * 5u], &mini[1], 5u);
        l->textMask |= (uint8_t)(1u << part);

        if (l->textMask == 0x0Fu) {
            char msg[DSTAR_TEXT_MAX];
            trimAscii(l->textBuf, 20u, msg, sizeof(msg));
            l->textMask = 0u;
            if (strcmp(l->call.text, msg) != 0) {
                memcpy(l->call.text, msg, sizeof(l->call.text));
                return true;
            }
        }
        return false;
    }

    /* 0x51..0x55: embedded 41-byte radio header recovery on late entry */
    if ((type & 0xF0u) == 0x50u) {
        uint8_t count = (uint8_t)(type & 0x0Fu);
        if (count == 0u || count > 5u) {
            l->slowHdrLen = 0u;
            return false;
        }

        if ((size_t)l->slowHdrLen + count > DSTAR_HDR_BYTES) {
            l->slowHdrLen = 0u;
            if (count < 5u)
                return false;
        }

        memcpy(&l->slowHdr[l->slowHdrLen], &mini[1], count);
        l->slowHdrLen = (uint8_t)(l->slowHdrLen + count);

        if (l->slowHdrLen == DSTAR_HDR_BYTES) {
            struct dstarCallInfo parsed;
            memset(&parsed, 0, sizeof(parsed));
            bool ok = dstarLink_parseHeader(l->slowHdr, &parsed);
            l->slowHdrLen = 0u;
            if (ok)
                return applyHeaderFields(&l->call, &parsed);
        } else if (count < 5u) {
            /* Short packet marks end of a header block: resync for next copy */
            l->slowHdrLen = 0u;
        }
    }

    return false;
}

void dstarLink_init(struct dstarLink *l, const struct dstarLinkCallbacks *cb,
                    void *ctx)
{
    if (l == NULL)
        return;

    memset(l, 0, sizeof(*l));
    if (cb != NULL)
        l->cb = *cb;
    l->ctx = ctx;
    resetSlowData(l);
}

void dstarLink_reset(struct dstarLink *l)
{
    if (l == NULL)
        return;

    struct dstarLinkCallbacks cb = l->cb;
    void *ctx = l->ctx;
    dstarLink_init(l, &cb, ctx);
}

void dstarLink_header(struct dstarLink *l,
                      const int8_t soft660[DSTAR_HDR_BITS], long long nowMs)
{
    if (l == NULL || soft660 == NULL)
        return;

    uint8_t hdr41[DSTAR_HDR_BYTES];
    if (!dstarFec_decodeHeader(soft660, hdr41)) {
        l->badFrames++;
        return;
    }

    struct dstarCallInfo parsed;
    memset(&parsed, 0, sizeof(parsed));
    if (!dstarLink_parseHeader(hdr41, &parsed)) {
        l->badFrames++;
        return;
    }

    l->goodFrames++;

    /* End any previous active call cleanly before starting the new header */
    if (l->call.active) {
        l->call.active = false;
        if (l->cb.onCallEnd != NULL)
            l->cb.onCallEnd(&l->call, l->ctx);
    }

    memset(&l->call, 0, sizeof(l->call));
    applyHeaderFields(&l->call, &parsed);
    l->call.active = true;
    l->lastFrameMs = nowMs;
    resetSlowData(l);

    if (l->cb.onCallStart != NULL)
        l->cb.onCallStart(&l->call, l->ctx);
}

void dstarLink_voiceFrame(struct dstarLink *l,
                          const uint8_t frame12[DSTAR_DV_FRAME_BYTES],
                          bool isSync, long long nowMs)
{
    if (l == NULL || frame12 == NULL)
        return;

    l->goodFrames++;
    l->lastFrameMs = nowMs;

    bool newlyStarted = !l->call.active;
    if (newlyStarted) {
        memset(&l->call, 0, sizeof(l->call));
        l->call.active = true;
        resetSlowData(l);
        if (l->cb.onCallStart != NULL)
            l->cb.onCallStart(&l->call, l->ctx);
    }

    if (isSync) {
        /* Frame 0 of superframe carries {0x55, 0x2D, 0x16}: align slow pairs */
        l->slowPhase = 0u;
    } else {
        uint8_t slow3[DSTAR_DV_SLOW_BYTES];
        memcpy(slow3, &frame12[DSTAR_DV_VOICE_BYTES], DSTAR_DV_SLOW_BYTES);
        dstarFec_scrambleSlowData(slow3);

        if (l->slowPhase == 0u) {
            memcpy(&l->slowMini[0], slow3, DSTAR_DV_SLOW_BYTES);
            l->slowPhase = 1u;
        } else {
            memcpy(&l->slowMini[3], slow3, DSTAR_DV_SLOW_BYTES);
            l->slowPhase = 0u;
            if (processSlowMiniPacket(l, l->slowMini)
                && l->cb.onCallUpdate != NULL) {
                l->cb.onCallUpdate(&l->call, l->ctx);
            }
        }
    }

    if (l->cb.onVoice != NULL)
        l->cb.onVoice(frame12, l->ctx);
}

void dstarLink_eot(struct dstarLink *l, long long nowMs)
{
    (void)nowMs;
    if (l == NULL || !l->call.active)
        return;

    l->call.active = false;
    resetSlowData(l);
    if (l->cb.onCallEnd != NULL)
        l->cb.onCallEnd(&l->call, l->ctx);
}

void dstarLink_tick(struct dstarLink *l, long long nowMs)
{
    if (l == NULL || !l->call.active)
        return;

    if ((nowMs - l->lastFrameMs) >= DSTAR_CALL_TIMEOUT_MS) {
        l->call.active = false;
        resetSlowData(l);
        if (l->cb.onCallEnd != NULL)
            l->cb.onCallEnd(&l->call, l->ctx);
    }
}

uint32_t dstarLink_goodFrames(const struct dstarLink *l)
{
    return (l != NULL) ? l->goodFrames : 0u;
}

uint32_t dstarLink_badFrames(const struct dstarLink *l)
{
    return (l != NULL) ? l->badFrames : 0u;
}
