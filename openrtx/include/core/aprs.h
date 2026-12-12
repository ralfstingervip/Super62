/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_CORE_H
#define APRS_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "protocols/APRS/Aprs.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * APRS receive/transmit, shared by the rtx thread (OpMode_APRS), the UI and
 * the PC link. Every function here is thread safe.
 *
 * While aprs_requested() is true the rtx config is overridden (threads.c):
 * FM, 25 kHz, rx = tx = aprs_frequency(), no tones, and OPMODE_APRS.
 * state.channel is not touched.
 */

#define APRS_DEFAULT_FREQ 145175000U /* Australia (WIA) */
#define APRS_HEARD_MAX    24         /* stations in the heard list */
#define APRS_RAW_MAX      8          /* frames buffered for the PC link */
#define APRS_MSG_MAX      8          /* messages in the inbox/outbox ring */
#define APRS_SYMBOL_COUNT 8          /* beacon symbol presets */
#define APRS_PATH_COUNT   5          /* beacon/message digipeater paths */

typedef struct {
    const char *name;
    uint32_t    freq;
} aprs_preset_t;

extern const aprs_preset_t aprs_presets[];
extern const uint8_t       aprs_nPresets;

/** The APRS frequency: cached settings.aprsFreq, or default if it is 0. */
uint32_t aprs_frequency(void);
void     aprs_setFrequency(uint32_t freq);

/** Map settings.aprsSsid to wire SSID: 0->7, 1..15->1..15, 16->0 (none). */
uint8_t  aprs_effectiveSsid(uint8_t setting);

/** Cache own callsign & SSID (called by UI on start/settings change). */
void     aprs_setMyCall(const char *call, uint8_t ssid);

/** Cache own TX digipeater path preset index (0..APRS_PATH_COUNT-1). */
void     aprs_setPath(uint8_t pathIdx);

/** Last digipeater that echoed our own frame. False if none yet. */
bool     aprs_lastDigi(char out[11], uint32_t *seq);

/** Enter / leave the APRS mode (UI). */
void     aprs_start(void);
void     aprs_stop(void);
bool     aprs_requested(void);
/** Bumped on every aprs_start() and aprs_stop(), to invalidate stale TX. */
uint32_t aprs_session(void);
/** Read requested and session atomically together; returns requested. */
bool     aprs_state(uint32_t *session);
/**
 * True if hz is in the worldwide amateur 2 m (144-148 MHz) or 70 cm
 * (420-450 MHz) envelope. Staying within regional band plans and sub-bands
 * is the operator's responsibility.
 */
bool     aprs_txAllowed(uint32_t hz);

/* ---- Receive (called by OpMode_APRS for each good frame) ---- */

void aprs_rxFrame(const uint8_t *frame, size_t len);

typedef struct {
    char        call[10];
    uint32_t    lastHeard;   /* getTick() ms */
    uint16_t    count;
    aprs_info_t info;
    char        tnc2[160];   /* whole frame as TNC2 text, truncated */
} aprs_station_t;

/** Number of stations heard, 0..APRS_HEARD_MAX. */
uint8_t aprs_heardCount(void);

/** Copy station idx (0 = most recently heard). False if out of range. */
bool aprs_heardGet(uint8_t idx, aprs_station_t *out);

/** Frames decoded since aprs_start() (all, including repeats). */
uint32_t aprs_rxTotal(void);

/** Bumped on every change, so the UI knows when to redraw. */
uint32_t aprs_generation(void);

/**
 * Raw frames for the PC link: each received frame gets the next sequence
 * number (from 1). Copies the oldest frame newer than *seq into buf, sets
 * *seq to its number and returns its length; returns 0 if there is none.
 * If the reader fell more than APRS_RAW_MAX behind, the missed frames are
 * skipped.
 */
size_t aprs_rawNext(uint32_t *seq, uint8_t *buf, size_t bufSize);

/* ---- Transmit (frames come from the PC link or on-radio beacon) ---- */

#define APRS_TXQ_MAX               4
#define APRS_BEACON_MSG_COUNT      6
#define APRS_BEACON_INTERVAL_COUNT 5

enum aprsTxResult {
    APRS_TX_OK = 0,
    APRS_TX_OFF,
    APRS_TX_BAD,
    APRS_TX_BAND,
    APRS_TX_FULL,
};

/** Queue a frame (no FCS). False if the queue is full, the frame is bad or
 *  the APRS mode is not running. */
bool aprs_txQueue(const uint8_t *frame, size_t len);

/** Canned beacon message text for idx (0..APRS_BEACON_MSG_COUNT-1). */
const char *aprs_beaconMsgName(uint8_t idx);

/** Format beacon comment text (idx 1: dynamic QRV VFO MHz; idx 5: custom). */
void aprs_formatBeaconMsg(uint8_t idx, uint32_t vfoHz, const char *comment,
                          char *out, size_t outSize);

/** Beacon interval in milliseconds (0 = Off, 1..4 = 10/20/30/60 min). */
uint32_t    aprs_beaconIntervalMs(uint8_t idx);
const char *aprs_beaconIntervalName(uint8_t idx);

/** Symbol presets (0..APRS_SYMBOL_COUNT-1). */
const char *aprs_symbolName(uint8_t idx);
void        aprs_symbolChars(uint8_t idx, char *table, char *code);

/** Digipeater path presets (0..APRS_PATH_COUNT-1). */
const char *aprs_pathName(uint8_t idx);
size_t      aprs_pathDigis(uint8_t idx, ax25_addr_t out[AX25_MAX_DIGIS]);

/**
 * Build and queue an on-radio APRS beacon UI frame with symbol, path,
 * VFO frequency (for QRV text) and custom comment.
 */
enum aprsTxResult aprs_sendBeaconEx(const char *callsign, uint8_t ssid,
                                    uint8_t msgIdx, int32_t latE4,
                                    int32_t lonE4, uint8_t symbolIdx,
                                    uint8_t pathIdx, uint32_t vfoHz,
                                    const char *comment);

/**
 * Build and queue an on-radio APRS beacon UI frame (default symbol/path).
 * Formats an uncompressed position packet if latE4 or lonE4 is non-zero
 * (coordinates in 1e-4 degrees), otherwise an APRS status packet.
 */
enum aprsTxResult aprs_sendBeacon(const char *callsign, uint8_t ssid,
                                  uint8_t msgIdx, int32_t latE4,
                                  int32_t lonE4);

/**
 * Distance (tenths of km) and 8-point compass bearing between two 1e-4 deg
 * positions. Returns false if either coordinate is (0,0) or out of range.
 */
bool aprs_distBrg(int32_t lat1E4, int32_t lon1E4,
                  int32_t lat2E4, int32_t lon2E4,
                  uint32_t *distTenthsKm, char brg[4]);

/* ---- Messaging (inbox ring, auto-ACK, outgoing with 3 retries) ---- */

typedef struct {
    char     from[10];
    char     to[10];
    char     text[68];
    char     msgId[6];
    uint32_t rxTick;
    bool     outgoing;
    bool     acked;
    bool     unread;
} aprs_msg_t;

uint8_t  aprs_msgCount(void);
bool     aprs_msgGet(uint8_t idx, aprs_msg_t *out);
uint8_t  aprs_msgUnread(void);
void     aprs_msgMarkRead(void);
uint32_t aprs_msgGen(void);
enum aprsTxResult aprs_sendMessage(const char *to, const char *text);

/** Take the next frame to send (OpMode_APRS). Returns its length or 0. */
size_t aprs_txNext(uint8_t *buf, size_t bufSize);

/** Counters for the UI and PC link. */
uint32_t aprs_txTotal(void);
void     aprs_txDrop(void);
uint32_t aprs_txDropped(void);
bool     aprs_txActive(void);
void     aprs_setTxActive(bool on);

/** Receive audio level of the last block, percent of full scale: set by
 *  OpMode_APRS, shown by the UI to check the RX gain (clipping at 100) */
void aprs_setAfLevel(uint8_t peak, uint8_t rms);
void aprs_getAfLevel(uint8_t *peak, uint8_t *rms);

#ifdef __cplusplus
}
#endif

#endif /* APRS_CORE_H */
