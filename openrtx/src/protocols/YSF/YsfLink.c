/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "protocols/YSF/YsfLink.h"

#define FICH_SOFT_OFF    (YSF_SYNC_DIBITS * 2u)
#define PAYLOAD_SOFT_OFF ((YSF_SYNC_DIBITS + YSF_FICH_DIBITS) * 2u)
#define BLOCK_SOFT_BITS  144u /* 72 dibits per block, 5 blocks per frame */

static bool decodeCallsign(const uint8_t in[10], char out[YSF_CALL_MAX])
{
    char tmp[YSF_CALL_MAX];
    size_t len = 0u;

    memset(out, 0, YSF_CALL_MAX);

    for (size_t i = 0; i < 10u; i++) {
        uint8_t c = in[i];
        if (c == 0x00u)
            break;
        if (c >= 0x20u && c <= 0x7Eu)
            tmp[len++] = (char)c;
        else
            tmp[len++] = ' ';
    }

    while (len > 0u && tmp[len - 1u] == ' ')
        len--;

    size_t start = 0u;
    while (start < len && tmp[start] == ' ')
        start++;
    len -= start;

    if (len == 0u)
        return false;

    memcpy(out, tmp + start, len);
    out[len] = '\0';
    return true;
}

static bool updateCallField(char dst[YSF_CALL_MAX], const uint8_t raw[10])
{
    char parsed[YSF_CALL_MAX];
    if (!decodeCallsign(raw, parsed))
        return false;
    if (strcmp(dst, parsed) == 0)
        return false;

    memcpy(dst, parsed, YSF_CALL_MAX);
    return true;
}

static bool updateRadioId(char dst[6], const uint8_t raw[5])
{
    char tmp[6];
    size_t len = 0u;

    for (size_t i = 0u; i < 5u; i++) {
        uint8_t c = raw[i];
        if (c == 0x00u)
            break;
        if (c >= 0x20u && c <= 0x7Eu)
            tmp[len++] = (char)c;
        else
            tmp[len++] = ' ';
    }

    while (len > 0u && tmp[len - 1u] == ' ')
        len--;

    size_t start = 0u;
    while (start < len && tmp[start] == ' ')
        start++;
    len -= start;

    if (len == 0u)
        return false;

    char parsed[6];
    memcpy(parsed, tmp + start, len);
    parsed[len] = '\0';
    if (strcmp(dst, parsed) == 0)
        return false;

    memcpy(dst, parsed, len + 1u);
    return true;
}

static bool updateCallFromFich(struct ysfCallInfo *call,
                               const struct ysfFich *fich)
{
    bool changed = false;
    bool voip = (fich->voip != 0u);

    if (call->dt != fich->dt) {
        call->dt = fich->dt;
        changed = true;
    }
    if (call->cm != fich->cm) {
        call->cm = fich->cm;
        changed = true;
    }
    if (call->mr != fich->mr) {
        call->mr = fich->mr;
        changed = true;
    }
    if (call->dgId != fich->sq) {
        call->dgId = fich->sq;
        changed = true;
    }
    if (call->voip != voip) {
        call->voip = voip;
        changed = true;
    }

    return changed;
}

static void extractHeaderTermDch(struct ysfLink *l, const uint8_t *pay,
                                 uint8_t csd1[20], bool *haveCsd1,
                                 uint8_t csd2[20], bool *haveCsd2)
{
    for (size_t b = 0; b < 5u; b++)
        memcpy(l->dchSoft + b * 72u, pay + b * BLOCK_SOFT_BITS, 72u);
    *haveCsd1 = ysf_dchLongDecode(l->dchSoft, csd1);

    for (size_t b = 0; b < 5u; b++)
        memcpy(l->dchSoft + b * 72u, pay + b * BLOCK_SOFT_BITS + 72u, 72u);
    *haveCsd2 = ysf_dchLongDecode(l->dchSoft, csd2);
}

static void handleHeader(struct ysfLink *l, const struct ysfFich *fich,
                         const uint8_t *pay, long long nowMs)
{
    uint8_t csd1[20];
    uint8_t csd2[20];
    bool haveCsd1 = false;
    bool haveCsd2 = false;

    extractHeaderTermDch(l, pay, csd1, &haveCsd1, csd2, &haveCsd2);

    /* If a different station starts a header without a terminator, end old */
    if (l->call.active && haveCsd1) {
        char newSrc[YSF_CALL_MAX];
        if (decodeCallsign(csd1 + 10u, newSrc) && l->call.src[0] != '\0'
            && strcmp(l->call.src, newSrc) != 0) {
            l->call.active = false;
            if (l->cb.onCallEnd != NULL)
                l->cb.onCallEnd(&l->call, l->ctx);
        }
    }

    bool newlyStarted = !l->call.active;
    if (newlyStarted) {
        memset(&l->call, 0, sizeof(l->call));
        l->call.active = true;
    }

    bool updated = updateCallFromFich(&l->call, fich);
    if (haveCsd1) {
        if (updateCallField(l->call.dst, csd1))
            updated = true;
        if (updateCallField(l->call.src, csd1 + 10u))
            updated = true;
    }
    if (haveCsd2) {
        if (updateCallField(l->call.down, csd2))
            updated = true;
        if (updateCallField(l->call.up, csd2 + 10u))
            updated = true;
    }

    l->lastFrameMs = nowMs;

    if (newlyStarted) {
        if (l->cb.onCallStart != NULL)
            l->cb.onCallStart(&l->call, l->ctx);
    } else if (updated) {
        if (l->cb.onCallUpdate != NULL)
            l->cb.onCallUpdate(&l->call, l->ctx);
    }
}

static void handleComm(struct ysfLink *l, const struct ysfFich *fich,
                       const uint8_t *pay, long long nowMs)
{
    bool newlyStarted = !l->call.active;
    if (newlyStarted) {
        memset(&l->call, 0, sizeof(l->call));
        l->call.active = true;
    }

    bool updated = updateCallFromFich(&l->call, fich);
    l->lastFrameMs = nowMs;

    switch (fich->dt) {
        case YSF_DT_VD2: {
            /* 5 blocks x (20 dibits Short DCH + 52 dibits VCH) */
            for (size_t b = 0; b < 5u; b++)
                memcpy(l->dchSoft + b * 40u, pay + b * BLOCK_SOFT_BITS, 40u);

            uint8_t dch10[10];
            if (ysf_dchShortDecode(l->dchSoft, dch10)) {
                if (fich->fn == 0u)
                    updated |= updateCallField(l->call.dst, dch10);
                else if (fich->fn == 1u)
                    updated |= updateCallField(l->call.src, dch10);
                else if (fich->fn == 2u)
                    updated |= updateCallField(l->call.down, dch10);
                else if (fich->fn == 3u)
                    updated |= updateCallField(l->call.up, dch10);
                else if (fich->fn == 5u)
                    updated |= updateRadioId(l->call.radioId, dch10 + 5u);
            }

            if (newlyStarted) {
                if (l->cb.onCallStart != NULL)
                    l->cb.onCallStart(&l->call, l->ctx);
            } else if (updated) {
                if (l->cb.onCallUpdate != NULL)
                    l->cb.onCallUpdate(&l->call, l->ctx);
            }

            if (l->cb.onVoice != NULL) {
                for (size_t b = 0; b < 5u; b++) {
                    const uint8_t *vch = pay + b * BLOCK_SOFT_BITS + 40u;
                    l->voice.codec = YSF_CODEC_AMBE2450_D;
                    l->voice.errs = ysf_vd2DecodeAmbe(vch, l->voice.u.ambe_d);
                    l->cb.onVoice(&l->voice, l->ctx);
                }
            }
            break;
        }

        case YSF_DT_VD1: {
            /* 5 blocks x (36 dibits Long DCH + 36 dibits VCH) */
            for (size_t b = 0; b < 5u; b++)
                memcpy(l->dchSoft + b * 72u, pay + b * BLOCK_SOFT_BITS, 72u);

            uint8_t dch20[20];
            if (ysf_dchLongDecode(l->dchSoft, dch20)) {
                if (fich->fn == 0u) {
                    updated |= updateCallField(l->call.dst, dch20);
                    updated |= updateCallField(l->call.src, dch20 + 10u);
                } else if (fich->fn == 1u) {
                    updated |= updateCallField(l->call.down, dch20);
                    updated |= updateCallField(l->call.up, dch20 + 10u);
                }
            }

            if (newlyStarted) {
                if (l->cb.onCallStart != NULL)
                    l->cb.onCallStart(&l->call, l->ctx);
            } else if (updated) {
                if (l->cb.onCallUpdate != NULL)
                    l->cb.onCallUpdate(&l->call, l->ctx);
            }

            if (l->cb.onVoice != NULL) {
                for (size_t b = 0; b < 5u; b++) {
                    const uint8_t *vch = pay + b * BLOCK_SOFT_BITS + 72u;
                    l->voice.codec = YSF_CODEC_AMBE3600;
                    l->voice.errs = 0u;
                    ysf_vd1UnpackAmbe(vch, l->voice.u.ambeFr);
                    l->cb.onVoice(&l->voice, l->ctx);
                }
            }
            break;
        }

        case YSF_DT_VOICE_FR: {
            /* 5 blocks x 72 dibits (144 soft bits) IMBE 7200x4400 */
            if (newlyStarted) {
                if (l->cb.onCallStart != NULL)
                    l->cb.onCallStart(&l->call, l->ctx);
            } else if (updated) {
                if (l->cb.onCallUpdate != NULL)
                    l->cb.onCallUpdate(&l->call, l->ctx);
            }

            if (l->cb.onVoice != NULL) {
                for (size_t b = 0; b < 5u; b++) {
                    const uint8_t *vch = pay + b * BLOCK_SOFT_BITS;
                    l->voice.codec = YSF_CODEC_IMBE7200;
                    l->voice.errs = 0u;
                    ysf_vfrUnpackImbe(vch, l->voice.u.imbeFr);
                    l->cb.onVoice(&l->voice, l->ctx);
                }
            }
            break;
        }

        case YSF_DT_DATA_FR:
        default:
            /* Data FR: track call metadata, no speech synthesis */
            if (newlyStarted) {
                if (l->cb.onCallStart != NULL)
                    l->cb.onCallStart(&l->call, l->ctx);
            } else if (updated) {
                if (l->cb.onCallUpdate != NULL)
                    l->cb.onCallUpdate(&l->call, l->ctx);
            }
            break;
    }
}

static void handleTerm(struct ysfLink *l, const struct ysfFich *fich,
                       const uint8_t *pay)
{
    if (!l->call.active)
        return;

    uint8_t csd1[20];
    uint8_t csd2[20];
    bool haveCsd1 = false;
    bool haveCsd2 = false;

    extractHeaderTermDch(l, pay, csd1, &haveCsd1, csd2, &haveCsd2);

    updateCallFromFich(&l->call, fich);
    if (haveCsd1) {
        updateCallField(l->call.dst, csd1);
        updateCallField(l->call.src, csd1 + 10u);
    }
    if (haveCsd2) {
        updateCallField(l->call.down, csd2);
        updateCallField(l->call.up, csd2 + 10u);
    }

    l->call.active = false;
    if (l->cb.onCallEnd != NULL)
        l->cb.onCallEnd(&l->call, l->ctx);
}

void ysfLink_init(struct ysfLink *l, const struct ysfLinkCallbacks *cb,
                  void *ctx)
{
    if (l == NULL)
        return;

    memset(l, 0, sizeof(*l));
    if (cb != NULL)
        l->cb = *cb;
    l->ctx = ctx;
}

void ysfLink_reset(struct ysfLink *l)
{
    if (l == NULL)
        return;

    struct ysfLinkCallbacks cb = l->cb;
    void *ctx = l->ctx;
    uint8_t dgIdFilter = l->dgIdFilter;

    memset(l, 0, sizeof(*l));
    l->cb         = cb;
    l->ctx        = ctx;
    l->dgIdFilter = dgIdFilter;
}

void ysfLink_setDgIdFilter(struct ysfLink *l, uint8_t dgId)
{
    if (l == NULL)
        return;

    l->dgIdFilter = (dgId <= 99u) ? dgId : 0u;
}

void ysfLink_frame(struct ysfLink *l, const struct ysfDemodFrame *frame,
                   long long nowMs)
{
    if (l == NULL || frame == NULL)
        return;

    struct ysfFich fich;
    if (!ysf_fichDecode(&frame->softBits[FICH_SOFT_OFF], &fich)) {
        l->badFrames++;
        return;
    }

    l->goodFrames++;

    bool accepted = (l->dgIdFilter == 0u) || (fich.sq == l->dgIdFilter);
    if (l->cb.onFich != NULL)
        l->cb.onFich(&fich, accepted, l->ctx);
    if (!accepted)
        return;

    const uint8_t *pay = &frame->softBits[PAYLOAD_SOFT_OFF];

    switch (fich.fi) {
        case YSF_FI_HEADER:
            handleHeader(l, &fich, pay, nowMs);
            break;
        case YSF_FI_COMM:
            handleComm(l, &fich, pay, nowMs);
            break;
        case YSF_FI_TERM:
            handleTerm(l, &fich, pay);
            break;
        case YSF_FI_TEST:
        default:
            break;
    }
}

void ysfLink_tick(struct ysfLink *l, long long nowMs)
{
    if (l == NULL || !l->call.active)
        return;

    if ((nowMs - l->lastFrameMs) >= YSF_CALL_TIMEOUT_MS) {
        l->call.active = false;
        if (l->cb.onCallEnd != NULL)
            l->cb.onCallEnd(&l->call, l->ctx);
    }
}

uint32_t ysfLink_goodFrames(const struct ysfLink *l)
{
    return (l != NULL) ? l->goodFrames : 0u;
}

uint32_t ysfLink_badFrames(const struct ysfLink *l)
{
    return (l != NULL) ? l->badFrames : 0u;
}
