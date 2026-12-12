/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "protocols/APRS/Aprs.h"

/* ---- FCS ---- */

uint16_t ax25_fcs(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFF;

    while (len--) {
        crc ^= *data++;
        for (int i = 0; i < 8; i++)
            crc = (crc & 1u) ? (uint16_t)((crc >> 1) ^ 0x8408u)
                             : (uint16_t)(crc >> 1);
    }

    return (uint16_t)(crc ^ 0xFFFFu);
}

/* ---- AX.25 frame decode ---- */

/* "CALL-SSID" from a 7 byte address field, out holds at least 10 bytes. */
static void addr_str(const uint8_t *a, char *out)
{
    size_t n = 0;

    for (int i = 0; i < 6; i++) {
        char c = (char)(a[i] >> 1);
        if (c == ' ')
            break;
        out[n++] = ((c > ' ') && (c < 0x7F)) ? c : '?';
    }

    uint8_t ssid = (a[6] >> 1) & 0x0F;
    if (ssid > 0) {
        out[n++] = '-';
        if (ssid >= 10)
            out[n++] = '1';
        out[n++] = (char)('0' + (ssid % 10));
    }

    out[n] = '\0';
}

bool ax25_decode(const uint8_t *frame, size_t len, ax25_frame_t *out)
{
    size_t nAddr = 0;

    memset(out, 0, sizeof(*out));

    /* Address fields end at the one with bit 0 set */
    for (;;) {
        if ((nAddr + 1) * 7 > len)
            return false;
        if (frame[nAddr * 7 + 6] & 0x01)
            break;
        if (++nAddr >= 2 + AX25_MAX_DIGIS)
            return false;
    }
    nAddr++;

    size_t p = nAddr * 7;
    if ((nAddr < 2) || (p + 2 > len))
        return false;

    /* UI frame (poll bit ignored), no layer 3 */
    if (((frame[p] & ~0x10) != 0x03) || (frame[p + 1] != 0xF0))
        return false;

    addr_str(&frame[0], out->dst);
    addr_str(&frame[7], out->src);
    for (size_t i = 2; i < nAddr; i++) {
        char *d = out->digi[out->nDigi++];
        addr_str(&frame[i * 7], d);
        if (frame[i * 7 + 6] & 0x80)
            strcat(d, "*");
    }

    out->info = &frame[p + 2];
    out->infoLen = (uint16_t)(len - p - 2);

    return true;
}

static bool valid_call(const char *call)
{
    if (call == NULL)
        return false;

    size_t len = strlen(call);
    while (len > 0 && call[len - 1] == ' ')
        len--;
    if (len == 0 || len > 6)
        return false;

    for (size_t i = 0; i < len; i++) {
        char c = call[i];
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
               || (c >= '0' && c <= '9');
        if (!ok)
            return false;
    }
    return true;
}

static void encode_addr(uint8_t *out, const char *call, uint8_t ssid,
                        bool cmd, bool last)
{
    size_t i = 0;

    while ((i < 6) && (call[i] != '\0') && (call[i] != ' ')) {
        char c = call[i];
        if ((c >= 'a') && (c <= 'z'))
            c = (char)(c - 'a' + 'A');
        out[i] = (uint8_t)((uint8_t)c << 1);
        i++;
    }
    while (i < 6) {
        out[i] = (uint8_t)(' ' << 1);
        i++;
    }

    out[6] = (uint8_t)(0x60u | ((ssid & 0x0Fu) << 1)
                       | (cmd ? 0x80u : 0x00u)
                       | (last ? 0x01u : 0x00u));
}

size_t ax25_encodeUiPath(const char *dst, uint8_t dstSsid,
                         const char *src, uint8_t srcSsid,
                         const ax25_addr_t *digis, size_t nDigis,
                         const char *info,
                         uint8_t *out, size_t outCap)
{
    if (!valid_call(dst) || !valid_call(src) || (dstSsid > 15u)
        || (srcSsid > 15u) || (out == NULL) || (nDigis > AX25_MAX_DIGIS))
        return 0;

    if (nDigis > 0u) {
        if (digis == NULL)
            return 0;
        for (size_t i = 0u; i < nDigis; i++) {
            if (!valid_call(digis[i].call) || (digis[i].ssid > 15u))
                return 0;
        }
    }

    size_t nAddr = 2u + nDigis;
    size_t infoLen = (info != NULL) ? strlen(info) : 0u;
    size_t total = nAddr * 7u + 2u + infoLen;

    if ((total > outCap) || (total > AX25_MAX_FRAME))
        return 0;

    encode_addr(&out[0], dst, dstSsid, true, false);
    encode_addr(&out[7], src, srcSsid, false, nDigis == 0u);
    for (size_t i = 0u; i < nDigis; i++) {
        encode_addr(&out[(2u + i) * 7u], digis[i].call, digis[i].ssid, false,
                    (i + 1u == nDigis));
    }

    size_t p = nAddr * 7u;
    out[p] = 0x03u;     /* UI frame control */
    out[p + 1] = 0xF0u; /* No layer 3 protocol */
    if (infoLen > 0u)
        memcpy(&out[p + 2], info, infoLen);

    return total;
}

size_t ax25_encodeUi(const char *dst, uint8_t dstSsid,
                     const char *src, uint8_t srcSsid,
                     const char *digi, uint8_t digiSsid,
                     const char *info,
                     uint8_t *out, size_t outCap)
{
    bool hasDigi = (digi != NULL) && (digi[0] != '\0') && (digi[0] != ' ');
    ax25_addr_t d = { digi, digiSsid };
    return ax25_encodeUiPath(dst, dstSsid, src, srcSsid,
                             hasDigi ? &d : NULL, hasDigi ? 1u : 0u,
                             info, out, outCap);
}

static void put(char *out, size_t size, size_t *n, char c)
{
    if (*n + 1 < size)
        out[(*n)++] = c;
}

static void puts_(char *out, size_t size, size_t *n, const char *s)
{
    while (*s)
        put(out, size, n, *s++);
}

static char printable(uint8_t c)
{
    return ((c >= ' ') && (c < 0x7F)) ? (char)c : '.';
}

size_t ax25_toTnc2(const ax25_frame_t *f, char *out, size_t outSize)
{
    size_t n = 0;

    if (outSize == 0)
        return 0;

    puts_(out, outSize, &n, f->src);
    put(out, outSize, &n, '>');
    puts_(out, outSize, &n, f->dst);
    for (int i = 0; i < f->nDigi; i++) {
        put(out, outSize, &n, ',');
        puts_(out, outSize, &n, f->digi[i]);
    }
    put(out, outSize, &n, ':');
    for (size_t i = 0; i < f->infoLen; i++)
        put(out, outSize, &n, printable(f->info[i]));

    out[n] = '\0';
    return n;
}

/* ---- APRS information field ---- */

static void copy_text(char *dst, size_t size, const uint8_t *s, size_t len)
{
    size_t n = 0;

    while ((n < len) && (n + 1 < size)) {
        dst[n] = printable(s[n]);
        n++;
    }

    dst[n] = '\0';
}

/* Fixed width name or addressee, trailing spaces removed. */
static void copy_name(char *dst, const uint8_t *s, size_t len)
{
    copy_text(dst, 10, s, len);
    for (size_t n = strlen(dst); (n > 0) && (dst[n - 1] == ' '); n--)
        dst[n - 1] = '\0';
}

/* Decimal digits, a space (position ambiguity) counts as 0; -1 if invalid. */
static int32_t digits(const uint8_t *s, int n)
{
    int32_t v = 0;

    for (int i = 0; i < n; i++) {
        if ((s[i] >= '0') && (s[i] <= '9'))
            v = v * 10 + (s[i] - '0');
        else if (s[i] == ' ')
            v = v * 10;
        else
            return -1;
    }

    return v;
}

/* Degrees plus minutes in hundredths to micro-degrees. */
static int32_t udeg(int32_t deg, int32_t hmin)
{
    return deg * 1000000 + (hmin * 500 + 1) / 3;
}

static bool isSymTable(uint8_t c)
{
    return (c == '/') || (c == '\\') || ((c >= 'A') && (c <= 'Z'))
        || ((c >= 'a') && (c <= 'j'));
}

/* "DDMM.hhN/DDDMM.hhW$" or compressed "/YYYYXXXX$csT". Returns the length. */
static size_t parse_pos(const uint8_t *p, size_t len, aprs_info_t *out)
{
    if ((len >= 19) && (digits(p, 1) >= 0)) {
        int32_t latD = digits(&p[0], 2), latM = digits(&p[2], 2);
        int32_t latH = digits(&p[5], 2), lonD = digits(&p[9], 3);
        int32_t lonM = digits(&p[12], 2), lonH = digits(&p[15], 2);

        if ((latD < 0) || (latD > 90) || (latM < 0) || (latM > 59)
            || (latH < 0) || (p[4] != '.') || (lonD < 0) || (lonD > 180)
            || (lonM < 0) || (lonM > 59) || (lonH < 0) || (p[14] != '.'))
            return 0;
        if (((p[7] != 'N') && (p[7] != 'S'))
            || ((p[17] != 'E') && (p[17] != 'W')))
            return 0;

        out->lat = udeg(latD, latM * 100 + latH);
        out->lon = udeg(lonD, lonM * 100 + lonH);
        if (p[7] == 'S')
            out->lat = -out->lat;
        if (p[17] == 'W')
            out->lon = -out->lon;
        out->symTable = (char)p[8];
        out->symCode = (char)p[18];
        out->hasPos = true;
        return 19;
    }

    if ((len >= 13) && isSymTable(p[0])) {
        int64_t y = 0, x = 0;

        for (int i = 1; i <= 8; i++) {
            if ((p[i] < '!') || (p[i] > '{'))
                return 0;
        }
        for (int i = 1; i <= 4; i++) {
            y = y * 91 + (p[i] - 33);
            x = x * 91 + (p[i + 4] - 33);
        }

        out->lat = (int32_t)(90000000 - (y * 1000000 + 190463) / 380926);
        out->lon = (int32_t)((x * 1000000 + 95231) / 190463 - 180000000);
        /* Overlay digits 0-9 are sent as a-j */
        out->symTable = (p[0] >= 'a') ? (char)(p[0] - 'a' + '0') : (char)p[0];
        out->symCode = (char)p[9];
        out->hasPos = true;
        return 13;
    }

    return 0;
}

void aprs_parse(const uint8_t *info, size_t len, aprs_info_t *out)
{
    size_t n;

    memset(out, 0, sizeof(*out));
    if (len == 0)
        return;

    switch (info[0]) {
        case '!':
        case '=':
        case '/':
        case '@': {
            size_t skip = ((info[0] == '/') || (info[0] == '@')) ? 8 : 1;
            if ((len < skip) || !(n = parse_pos(&info[skip], len - skip, out)))
                break;
            out->type = APRS_POSITION;
            n += skip;
            copy_text(out->text, sizeof(out->text), &info[n], len - n);
            return;
        }

        case ';':
            /* ;NAME_____*DDHHMMz<position> */
            if ((len < 18) || ((info[10] != '*') && (info[10] != '_')))
                break;
            if (!(n = parse_pos(&info[18], len - 18, out)))
                break;
            out->type = APRS_OBJECT;
            copy_name(out->name, &info[1], 9);
            n += 18;
            copy_text(out->text, sizeof(out->text), &info[n], len - n);
            return;

        case ')': {
            /* )NAME!<position>, name 3 to 9 characters */
            size_t e = 1;
            while ((e < len) && (e <= 10) && (info[e] != '!')
                   && (info[e] != '_'))
                e++;
            if ((e < 4) || (e > 10) || (e >= len))
                break;
            if (!(n = parse_pos(&info[e + 1], len - e - 1, out)))
                break;
            out->type = APRS_ITEM;
            copy_name(out->name, &info[1], e - 1);
            n += e + 1;
            copy_text(out->text, sizeof(out->text), &info[n], len - n);
            return;
        }

        case '>':
            out->type = APRS_STATUS;
            copy_text(out->text, sizeof(out->text), &info[1], len - 1);
            return;

        case ':': {
            /* :ADDRESSEE:text[{id[}reply]] */
            if ((len < 11) || (info[10] != ':'))
                break;
            out->type = APRS_MESSAGE;
            copy_name(out->name, &info[1], 9);

            const uint8_t *body = &info[11];
            size_t bodyLen = len - 11;
            while (bodyLen > 0u
                   && (body[bodyLen - 1u] == '\r'
                       || body[bodyLen - 1u] == '\n'))
                bodyLen--;

            /* Split optional {id (1..5 alnum, stop before '}' for reply-ack) */
            const uint8_t *brace = memchr(body, '{', bodyLen);
            if (brace != NULL) {
                const uint8_t *p = brace + 1;
                const uint8_t *end = body + bodyLen;
                size_t idLen = 0u;
                bool valid = true;
                while ((p + idLen < end) && (p[idLen] != '}')) {
                    uint8_t c = p[idLen];
                    bool alnum = (c >= 'A' && c <= 'Z')
                              || (c >= 'a' && c <= 'z')
                              || (c >= '0' && c <= '9');
                    if (!alnum || idLen >= 5u) {
                        valid = false;
                        break;
                    }
                    idLen++;
                }
                if (valid && idLen >= 1u && idLen <= 5u) {
                    memcpy(out->msgId, p, idLen);
                    out->msgId[idLen] = '\0';
                    bodyLen = (size_t)(brace - body);
                }
            }

            copy_text(out->text, sizeof(out->text), body, bodyLen);

            /* Detect ack<id> / rej<id> when no {id suffix was present */
            if (out->msgId[0] == '\0' && bodyLen >= 4u) {
                bool isAck = (memcmp(out->text, "ack", 3u) == 0);
                bool isRej = (memcmp(out->text, "rej", 3u) == 0);
                if (isAck || isRej) {
                    size_t idLen = 0u;
                    bool valid = true;
                    while (out->text[3u + idLen] != '\0') {
                        char c = out->text[3u + idLen];
                        bool alnum = (c >= 'A' && c <= 'Z')
                                  || (c >= 'a' && c <= 'z')
                                  || (c >= '0' && c <= '9');
                        if (!alnum || idLen >= 5u) {
                            valid = false;
                            break;
                        }
                        idLen++;
                    }
                    if (valid && idLen >= 1u && idLen <= 5u) {
                        out->isAck = isAck;
                        out->isRej = isRej;
                        memcpy(out->msgId, &out->text[3u], idLen + 1u);
                    }
                }
            }
            return;
        }

        case '`':
        case '\'':
            /* Mic-E: the position needs the destination, see parseFrame */
            if (len < 9)
                break;
            out->type = APRS_MICE;
            out->symCode = (char)info[7];
            out->symTable = (char)info[8];
            copy_text(out->text, sizeof(out->text), &info[9], len - 9);
            return;

        default:
            break;
    }

    /* Unknown or malformed: raw text */
    memset(out, 0, sizeof(*out));
    copy_text(out->text, sizeof(out->text), info, len);
}

/* Mic-E latitude digits, N/S, longitude offset and E/W are in the dst. */
static void mice_pos(const char *dst, const uint8_t *info, aprs_info_t *out)
{
    int32_t d[6];

    for (int i = 0; i < 6; i++) {
        char c = dst[i];
        if ((c >= '0') && (c <= '9'))
            d[i] = c - '0';
        else if ((c >= 'A') && (c <= 'J'))
            d[i] = c - 'A';
        else if ((c >= 'P') && (c <= 'Y'))
            d[i] = c - 'P';
        else if ((c == 'K') || (c == 'L') || (c == 'Z'))
            d[i] = 0; /* ambiguity */
        else
            return;
    }

    int32_t latD = d[0] * 10 + d[1];
    int32_t latH = (d[2] * 10 + d[3]) * 100 + d[4] * 10 + d[5];
    int32_t lonD = info[1] - 28;
    int32_t lonM = info[2] - 28;
    int32_t lonH = info[3] - 28;

    if (dst[4] >= 'P')
        lonD += 100;
    if ((lonD >= 180) && (lonD <= 189))
        lonD -= 80;
    else if ((lonD >= 190) && (lonD <= 199))
        lonD -= 190;
    if (lonM >= 60)
        lonM -= 60;

    if ((latD > 90) || (latH >= 6000) || (lonD < 0) || (lonD > 180)
        || (lonM < 0) || (lonM > 59) || (lonH < 0) || (lonH > 99))
        return;

    out->lat = udeg(latD, latH);
    out->lon = udeg(lonD, lonM * 100 + lonH);
    if (dst[3] < 'P')
        out->lat = -out->lat;
    if (dst[5] >= 'P')
        out->lon = -out->lon;
    out->hasPos = true;

    /* Mic-E A/B/C message status bits from dst[0..2] */
    uint8_t abc = 0u;
    bool custom = false;
    for (int i = 0; i < 3; i++) {
        char c = dst[i];
        uint8_t bit = 0u;
        if (c >= 'P' && c <= 'Z') {
            bit = 1u;
        } else if (c >= 'A' && c <= 'K') {
            bit = 1u;
            custom = true;
        }
        abc = (uint8_t)((abc << 1) | bit);
    }
    static const char *const stdStatus[8] = {
        "Emergency", "Priority",  "Special",  "Committed",
        "Returning", "In Service", "En Route", "Off Duty",
    };
    static const char *const custStatus[8] = {
        "Emergency", "Custom-6", "Custom-5", "Custom-4",
        "Custom-3",  "Custom-2", "Custom-1", "Custom-0",
    };
    const char *label = custom ? custStatus[abc] : stdStatus[abc];
    strncpy(out->micEStatus, label, sizeof(out->micEStatus) - 1u);
    out->micEStatus[sizeof(out->micEStatus) - 1u] = '\0';
    out->emergency = (abc == 0u);

    /* Mic-E speed (knots -> km/h) and course (deg) from info[4..6] */
    int sp = (int)info[4] - 28;
    int dc = (int)info[5] - 28;
    int se = (int)info[6] - 28;
    if (sp >= 0 && dc >= 0 && se >= 0) {
        int speedKt = sp * 10 + dc / 10;
        int course = (dc % 10) * 100 + se;
        if (speedKt >= 800)
            speedKt -= 800;
        if (course >= 400)
            course -= 400;
        if (speedKt >= 0 && speedKt < 800 && course >= 0 && course <= 360) {
            out->speedKmh = (uint16_t)((speedKt * 1852 + 500) / 1000);
            out->courseDeg = (uint16_t)course;
            out->hasSpeedCourse = true;
        }
    }
}

void aprs_parseFrameEx(const ax25_frame_t *f, aprs_info_t *out,
                       char innerSrc[10])
{
    if (innerSrc != NULL)
        innerSrc[0] = '\0';

    if ((f->infoLen > 0u) && (f->info[0] == '}')) {
        /* Single-level third-party packet: }SRC>DST[,PATH]:INFO */
        const uint8_t *p = f->info + 1;
        size_t rem = (size_t)f->infoLen - 1u;
        const uint8_t *gt = memchr(p, '>', rem);
        if (gt != NULL) {
            size_t srcLen = (size_t)(gt - p);
            const uint8_t *afterGt = gt + 1;
            size_t remAfterGt = (size_t)((p + rem) - afterGt);
            const uint8_t *colon = memchr(afterGt, ':', remAfterGt);
            if ((srcLen >= 1u) && (srcLen <= 9u) && (colon != NULL)) {
                const uint8_t *comma =
                    memchr(afterGt, ',', (size_t)(colon - afterGt));
                const uint8_t *dstEnd = (comma != NULL) ? comma : colon;
                size_t dstLen = (size_t)(dstEnd - afterGt);
                const uint8_t *innerInfo = colon + 1;
                size_t innerLen = (size_t)((p + rem) - innerInfo);
                if ((dstLen >= 1u) && (dstLen <= 9u) && (innerLen > 0u)
                    && (innerInfo[0] != '}')) {
                    char dstBuf[10];
                    memcpy(dstBuf, afterGt, dstLen);
                    dstBuf[dstLen] = '\0';

                    aprs_parse(innerInfo, innerLen, out);
                    if ((out->type == APRS_MICE) && (dstLen >= 6u)
                        && (dstBuf[6] == '\0' || dstBuf[6] == '-'))
                        mice_pos(dstBuf, innerInfo, out);
                    out->viaIgate = true;
                    if (innerSrc != NULL) {
                        memcpy(innerSrc, p, srcLen);
                        innerSrc[srcLen] = '\0';
                    }
                    return;
                }
            }
        }
    }

    aprs_parse(f->info, f->infoLen, out);

    /* dst is "CCCCCC" or "CCCCCC-N": six characters needed */
    if ((out->type == APRS_MICE) && (strlen(f->dst) >= 6u)
        && (f->dst[6] == '\0' || f->dst[6] == '-'))
        mice_pos(f->dst, f->info, out);
}

void aprs_parseFrame(const ax25_frame_t *f, aprs_info_t *out)
{
    aprs_parseFrameEx(f, out, NULL);
}
