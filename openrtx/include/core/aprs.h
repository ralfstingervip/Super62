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

typedef struct {
    const char *name;
    uint32_t    freq;
} aprs_preset_t;

extern const aprs_preset_t aprs_presets[];
extern const uint8_t       aprs_nPresets;

/** The APRS frequency: cached settings.aprsFreq, or default if it is 0. */
uint32_t aprs_frequency(void);
void     aprs_setFrequency(uint32_t freq);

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

/* ---- Transmit (frames come from the PC link) ---- */

#define APRS_TXQ_MAX 4

/** Queue a frame (no FCS). False if the queue is full, the frame is bad or
 *  the APRS mode is not running. */
bool aprs_txQueue(const uint8_t *frame, size_t len);

/** Take the next frame to send (OpMode_APRS). Returns its length or 0. */
size_t aprs_txNext(uint8_t *buf, size_t bufSize);

/** Counters for the UI and PC link. */
uint32_t aprs_txTotal(void);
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
