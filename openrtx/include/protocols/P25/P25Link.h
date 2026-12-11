/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_P25_LINK_H
#define OPENRTX_P25_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "protocols/P25/P25Demod.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * P25 Phase 1 Layer 2 framing, status symbol stripping, DUID dispatch,
 * FEC decoding, and IMBE 72-dibit deinterleaver (TIA-102.BAAA / BABA).
 */

struct p25SoftBit {
    uint8_t bit;
    uint8_t conf; /* 0..255, exact layout match to mbe_soft_bit */
};

enum p25Duid {
    P25_DUID_HDU   = 0x0,
    P25_DUID_TDU   = 0x3,
    P25_DUID_LDU1  = 0x5,
    P25_DUID_TSDU  = 0x7,
    P25_DUID_LDU2  = 0xA,
    P25_DUID_PDU   = 0xC,
    P25_DUID_TDULC = 0xF
};

enum p25EventType {
    P25_EV_HDU = 0,
    P25_EV_LC,
    P25_EV_ES,
    P25_EV_TDU,
    P25_EV_TSBK,
    P25_EV_MBT,
    P25_EV_LOCK,
    P25_EV_LOST
};

struct p25CallInfo {
    uint16_t nac;
    uint16_t tgid;
    uint32_t dst;
    uint32_t src;
    uint8_t  algId;
    uint16_t keyId;
    uint8_t  mfid;
    bool     ids;
    bool     group;
    bool     encrypted;
    bool     emergency;
    bool     lateEntry;
    bool     nacKnown;
    bool     encKnown;
};

struct p25Event {
    enum p25EventType  type;
    uint16_t           nac;
    uint8_t            duid;
    struct p25CallInfo call;
    uint8_t            tsbk[12];
    uint8_t            mbtHdr[12];
    uint8_t            mbtData[36];
    uint8_t            mbtBlocks;
};

typedef void (*p25LinkEventFn)(const struct p25Event *ev, void *ctx);
typedef void (*p25LinkImbeFn)(const struct p25SoftBit imbeFr[8][23],
                              void *ctx);

/**
 * Return true if ALGID indicates encrypted voice (anything other than 0x80
 * clear/unencrypted; 0x00 is ACCORDION 1.3 per TIA-102.AAAD).
 */
bool p25_algid_is_enc(uint8_t algId);

struct p25Link {
    /* Embedded Layer 1 demodulator */
    struct p25Demod demod;

    /* Public statistics & link status */
    uint32_t goodFrames;
    uint32_t badFrames;
    uint32_t tsbkGood;
    uint32_t tsbkBad;
    bool     locked;
    bool     inverted;
    uint8_t  symbolError;
    uint16_t nac;
    bool     nacKnown;

    /* Current call metadata & LSD */
    struct p25CallInfo call;
    uint8_t  lsd[2];
    bool     lsdValid;

    /* Internal framing state */
    uint8_t  state;
    uint8_t  duid;
    uint16_t wireDibit;
    uint16_t dataDibit;
    uint8_t  nidDibit;
    uint64_t nidRaw;
    bool     seenHdu;

    /* Inner code / RS assembly */
    uint32_t bitAcc;
    uint8_t  bitCount;
    uint8_t  rsSyms[36];
    uint8_t  erasures[36];
    uint8_t  symIdx;
    uint8_t  nErasures;

    /* LSD accumulator */
    uint32_t lsdBits;

    /* Trellis block buffers (TSDU / AMBT PDU) */
    float    trellisSyms[98];
    uint8_t  blockIdx;
    bool     blockGood;
    uint8_t  mbtHdr[12];
    uint8_t  mbtData[36];
    uint8_t  mbtBlocks;

    /* Deinterleaved IMBE voice frame buffer */
    struct p25SoftBit imbeFr[8][23];

    /* Callbacks */
    p25LinkEventFn onEvent;
    p25LinkImbeFn  onImbe;
    void          *ctx;
};

/**
 * Initialise the P25 Layer 2 link decoder (and embedded Layer 1 demodulator).
 */
void p25Link_init(struct p25Link *l, p25LinkEventFn onEvent,
                  p25LinkImbeFn onImbe, void *ctx);

/**
 * Reset link & demodulator state (retune / new channel), preserving callbacks.
 */
void p25Link_reset(struct p25Link *l);

/**
 * Feed 48 kHz signed 16-bit baseband samples through P25Demod into P25Link.
 */
void p25Link_feed(struct p25Link *l, const int16_t *samples, size_t count);

/**
 * Notify link layer of a Frame Sync lock (for direct symbol injection tests).
 */
void p25Link_onSync(struct p25Link *l);

/**
 * Feed a single post-Frame-Sync wire symbol directly into the link parser.
 * softSym is the normalized C4FM symbol (use p25_dibitToLevel(dibit) for
 * ideal hard-decision injection).
 */
enum p25DemodAction p25Link_feedSymbol(struct p25Link *l, uint8_t dibit,
                                       float softSym, uint8_t msbConf,
                                       uint8_t lsbConf);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_P25_LINK_H */
