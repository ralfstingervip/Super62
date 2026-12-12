/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_APRS_H
#define OPENRTX_APRS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * APRS over AX.25 UI frames, Bell 202 AFSK at 1200 baud (mark 1200 Hz, space
 * 2200 Hz), NRZI, HDLC flags and bit stuffing, CRC-16/X.25 FCS.
 *
 * A "frame" in this API is the AX.25 frame from the first address byte to the
 * last info byte: no flags, no FCS (the same bytes a KISS data frame carries).
 */

#define AFSK_SAMPLE_RATE 24000 /**< Modem sample rate, 20 samples per bit */
#define AX25_MAX_FRAME   330   /**< 10 addresses + ctrl + pid + 256 info    */
#define AX25_MAX_DIGIS   8

/* ---- FCS ---- */

/** CRC-16/X.25: "123456789" -> 0x906E. Sent low byte first. */
uint16_t ax25_fcs(const uint8_t *data, size_t len);

/* ---- Demodulator ---- */

typedef void (*ax25_frameCb)(const uint8_t *frame, size_t len, void *ctx);

/**
 * Demodulator state. Opaque to callers, sized for a static allocation.
 */
typedef struct {
    uint32_t priv[522];
} afsk_demod_t;

/** Reset the demodulator. Input is AFSK_SAMPLE_RATE mono signed 16 bit. */
void afsk_demodInit(afsk_demod_t *d);

/**
 * Feed samples; cb is called (from inside this call) once for every frame
 * whose FCS checks, with the FCS stripped. A frame that more than one slicer
 * decodes is reported once.
 */
void afsk_demodProcess(afsk_demod_t *d, const int16_t *samples, size_t n,
                       ax25_frameCb cb, void *ctx);

/* ---- Modulator ---- */

/**
 * Modulator state: streams the samples of one frame, so a 300 ms preamble
 * does not need a buffer.
 */
typedef struct {
    uint8_t  frame[AX25_MAX_FRAME + 2]; /* frame + FCS */
    uint16_t len;
    uint16_t preFlags;
    uint16_t postFlags;
    uint32_t bitPos;   /* private */
    uint32_t phase;    /* private */
    uint8_t  ones;     /* private */
    uint8_t  tone;     /* private */
    uint8_t  sample;   /* private */
    uint8_t  state;    /* private */
    int16_t  amplitude;
} afsk_mod_t;

/**
 * Start a frame. preFlags HDLC flags go before it (TXDELAY, 1 flag = 6.67 ms)
 * and postFlags after it. amplitude is the peak sample value.
 * Returns false if len is 0 or above AX25_MAX_FRAME.
 */
bool afsk_modInit(afsk_mod_t *m, const uint8_t *frame, size_t len,
                  uint16_t preFlags, uint16_t postFlags, int16_t amplitude);

/** Write up to n samples at AFSK_SAMPLE_RATE. Returns 0 when the frame is done. */
size_t afsk_modRead(afsk_mod_t *m, int16_t *out, size_t n);

/* ---- AX.25 frame decode ---- */

typedef struct {
    char    dst[10];                     /* "APZ001"                     */
    char    src[10];                     /* "VK5URD-1"                   */
    char    digi[AX25_MAX_DIGIS][11];    /* "WIDE1-1", "*" appended if H */
    uint8_t nDigi;
    const uint8_t *info;                 /* points into the frame buffer */
    uint16_t infoLen;
} ax25_frame_t;

/** Split a UI frame. Returns false if it is not a UI frame with PID 0xF0. */
bool ax25_decode(const uint8_t *frame, size_t len, ax25_frame_t *out);

typedef struct {
    const char *call;
    uint8_t     ssid;
} ax25_addr_t;

/**
 * Encode an AX.25 UI frame with 0..AX25_MAX_DIGIS digipeaters (PID 0xF0,
 * no flags, no FCS). Returns the encoded frame length in bytes, or 0 on error.
 */
size_t ax25_encodeUiPath(const char *dst, uint8_t dstSsid,
                         const char *src, uint8_t srcSsid,
                         const ax25_addr_t *digis, size_t nDigis,
                         const char *info,
                         uint8_t *out, size_t outCap);

/**
 * Encode an AX.25 UI frame (PID 0xF0, no flags, no FCS).
 * dst and src must be non-empty; digi may be NULL or empty for direct TX.
 * Returns the encoded frame length in bytes, or 0 on error.
 */
size_t ax25_encodeUi(const char *dst, uint8_t dstSsid,
                     const char *src, uint8_t srcSsid,
                     const char *digi, uint8_t digiSsid,
                     const char *info,
                     uint8_t *out, size_t outCap);

/**
 * TNC2 text, "VK5URD-1>APZ001,WIDE1-1:>C62 APRS test", always 0-terminated.
 * Non-printable info bytes are written as '.'. Returns the string length.
 */
size_t ax25_toTnc2(const ax25_frame_t *f, char *out, size_t outSize);

/* ---- APRS information field ---- */

typedef enum {
    APRS_OTHER = 0,
    APRS_POSITION,   /* ! = / @ uncompressed or compressed */
    APRS_STATUS,     /* >                                  */
    APRS_MESSAGE,    /* :                                  */
    APRS_OBJECT,     /* ;                                  */
    APRS_ITEM,       /* )                                  */
    APRS_MICE,       /* ` ' (position by aprs_parseFrame)   */
} aprs_type_t;

typedef struct {
    aprs_type_t type;
    bool     hasPos;
    int32_t  lat;            /* micro-degrees, north positive            */
    int32_t  lon;            /* micro-degrees, east positive             */
    char     symTable;       /* '/' or '\\' or overlay                   */
    char     symCode;
    char     name[10];       /* object/item name, or message addressee   */
    char     text[68];       /* comment, status or message text          */
    bool     viaIgate;       /* unwrapped from '}' third-party packet    */
    char     msgId[6];       /* message {id or ack/rej id (1..5 alnum)   */
    bool     isAck;          /* message is ack<id>                       */
    bool     isRej;          /* message is rej<id>                       */
    bool     emergency;      /* Mic-E status 000 (Emergency)             */
    char     micEStatus[16]; /* Mic-E status label ("" if not Mic-E)     */
    bool     hasSpeedCourse; /* Mic-E speed and course decoded           */
    uint16_t speedKmh;       /* ground speed, km/h                       */
    uint16_t courseDeg;      /* course, degrees (0..360)                 */
} aprs_info_t;

/** Parse the info field. Unknown types give APRS_OTHER with text = raw info. */
void aprs_parse(const uint8_t *info, size_t len, aprs_info_t *out);

/**
 * Parse the info field of a decoded frame. Same as aprs_parse, plus Mic-E
 * position/status/speed/course and single-level third-party ('}') unwrapping.
 */
void aprs_parseFrame(const ax25_frame_t *f, aprs_info_t *out);

/**
 * Same as aprs_parseFrame, also writing the inner source callsign into
 * innerSrc (if non-NULL) when a third-party ('}') packet was unwrapped.
 */
void aprs_parseFrameEx(const ax25_frame_t *f, aprs_info_t *out,
                       char innerSrc[10]);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_APRS_H */
