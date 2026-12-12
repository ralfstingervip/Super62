/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "protocols/P25/P25Fec.h"
#include "protocols/P25/P25Link.h"

enum linkState {
    LINK_IDLE = 0,
    LINK_NID,
    LINK_HDU,
    LINK_LDU1,
    LINK_LDU2,
    LINK_TSDU,
    LINK_PDU_HDR,
    LINK_PDU_DATA,
    LINK_TDULC,
    LINK_DRAIN
};

/*
 * TIA-102.BABA §7.5 72-dibit (144-bit) IMBE intra-frame deinterleaver LUTs:
 * For dibit d in 0..71:
 *   MSB -> imbeFr[imbeW[d]][imbeX[d]]
 *   LSB -> imbeFr[imbeY[d]][imbeZ[d]]
 */
static uint8_t imbeW[72];
static uint8_t imbeX[72];
static uint8_t imbeY[72];
static uint8_t imbeZ[72];
static bool imbeReady;

static void linearToImbe(int lin, uint8_t *vec, uint8_t *bit)
{
    static const uint8_t base[8] = { 0, 23, 46, 69, 92, 107, 122, 137 };
    static const uint8_t len[8]  = { 23, 23, 23, 23, 15, 15, 15, 7 };

    for (int u = 0; u < 8; u++) {
        if (lin < (int)(base[u] + len[u])) {
            *vec = (uint8_t)u;
            *bit = (uint8_t)((len[u] - 1) - (lin - base[u]));
            return;
        }
    }
    *vec = 7u;
    *bit = 0u;
}

static void initImbeTables(void)
{
    if (imbeReady)
        return;

    for (int d = 0; d < 72; d++) {
        int col = d / 3;
        int pair = d % 3;
        int linA = (2 * pair) * 24 + col;
        int linB = (2 * pair + 1) * 24 + col;
        int linMsb = ((col & 1) == 0) ? linA : linB;
        int linLsb = ((col & 1) == 0) ? linB : linA;

        linearToImbe(linMsb, &imbeW[d], &imbeX[d]);
        linearToImbe(linLsb, &imbeY[d], &imbeZ[d]);
    }

    imbeReady = true;
}

bool p25_algid_is_enc(uint8_t algId)
{
    return algId != 0x80u;
}

static void emitEvent(struct p25Link *l, const struct p25Event *ev)
{
    if (l->onEvent != NULL)
        l->onEvent(ev, l->ctx);
}

static void resetCallMeta(struct p25Link *l)
{
    uint16_t nac = l->nac;
    bool nacKnown = l->nacKnown;

    memset(&l->call, 0, sizeof(l->call));
    l->call.nac = nac;
    l->call.nacKnown = nacKnown;
    l->call.algId = 0x80u;
    l->seenHdu = false;
}

static void packHexToBytes(const uint8_t *hex, int nHex, uint8_t *out)
{
    int bi = 0;
    for (int i = 0; i + 3 < nHex; i += 4) {
        uint8_t h0 = hex[i]     & 0x3Fu;
        uint8_t h1 = hex[i + 1] & 0x3Fu;
        uint8_t h2 = hex[i + 2] & 0x3Fu;
        uint8_t h3 = hex[i + 3] & 0x3Fu;
        out[bi++] = (uint8_t)((h0 << 2) | (h1 >> 4));
        out[bi++] = (uint8_t)((h1 << 4) | (h2 >> 2));
        out[bi++] = (uint8_t)((h2 << 6) |  h3);
    }
}

static int rsDecodeWithFallback(uint8_t *syms, int n, int k,
                                const uint8_t *erasures, int nErasures)
{
    int errs = -1;
    if (nErasures > 0 && nErasures <= (n - k))
        errs = p25_rsDecode(syms, n, k, erasures, nErasures);
    if (errs < 0)
        errs = p25_rsDecode(syms, n, k, NULL, 0);
    return errs;
}

static enum p25DemodAction enterDrain(struct p25Link *l)
{
    if ((l->wireDibit % 36u) == 0u) {
        l->state = LINK_IDLE;
        return P25_DEMOD_FRAME_DONE;
    }
    l->state = LINK_DRAIN;
    return P25_DEMOD_CONTINUE;
}

static void parseLcWord(struct p25Link *l, const uint8_t lc[9])
{
    /* TIA-102.AABF: bit 7 is Protect Flag (PF), bit 6 is Implicit/Explicit SF */
    if ((lc[0] & 0x80u) != 0u) {
        l->call.encrypted = true;
        l->call.encKnown = true;
        return;
    }

    bool implicit = (lc[0] & 0x40u) != 0u;
    uint8_t lco = lc[0] & 0x3Fu;
    uint8_t mfid = lc[1];

    l->call.nac = l->nac;
    l->call.nacKnown = l->nacKnown;
    l->call.mfid = mfid;
    l->call.lateEntry = !l->seenHdu;

    if (!implicit && lco == 0x00u && (mfid == 0x00u || mfid == 0x90u)) {
        /* Group Voice Channel User (or Motorola Group Regroup VCU) */
        uint8_t opts = lc[2];
        uint16_t tgid = (uint16_t)(((uint16_t)lc[4] << 8) | lc[5]);
        uint32_t src = ((uint32_t)lc[6] << 16)
                     | ((uint32_t)lc[7] << 8)
                     |  (uint32_t)lc[8];
        l->call.group = true;
        l->call.tgid = tgid;
        l->call.dst = tgid;
        l->call.src = src;
        l->call.emergency = (opts & 0x80u) != 0u;
        if ((opts & 0x40u) != 0u)
            l->call.encrypted = true;
        l->call.encKnown = true;
        l->call.ids = true;
    } else if (!implicit && lco == 0x03u && mfid == 0x00u) {
        /* Unit-to-Unit Voice Channel User */
        uint8_t opts = lc[2];
        uint32_t dst = ((uint32_t)lc[3] << 16)
                     | ((uint32_t)lc[4] << 8)
                     |  (uint32_t)lc[5];
        uint32_t src = ((uint32_t)lc[6] << 16)
                     | ((uint32_t)lc[7] << 8)
                     |  (uint32_t)lc[8];
        l->call.group = false;
        l->call.tgid = 0u;
        l->call.dst = dst;
        l->call.src = src;
        l->call.emergency = (opts & 0x80u) != 0u;
        if ((opts & 0x40u) != 0u)
            l->call.encrypted = true;
        l->call.encKnown = true;
        l->call.ids = true;
    }
}

static void feedImbeDibit(struct p25Link *l, int vcPos, uint8_t dibit,
                          uint8_t msbConf, uint8_t lsbConf)
{
    if (vcPos == 0)
        memset(l->imbeFr, 0, sizeof(l->imbeFr));

    l->imbeFr[imbeW[vcPos]][imbeX[vcPos]].bit  = (uint8_t)((dibit >> 1) & 1u);
    l->imbeFr[imbeW[vcPos]][imbeX[vcPos]].conf = msbConf;
    l->imbeFr[imbeY[vcPos]][imbeZ[vcPos]].bit  = (uint8_t)(dibit & 1u);
    l->imbeFr[imbeY[vcPos]][imbeZ[vcPos]].conf = lsbConf;

    if (vcPos == 71 && l->onImbe != NULL)
        l->onImbe((const struct p25SoftBit (*)[23])l->imbeFr, l->ctx);
}

static void finishHdu(struct p25Link *l)
{
    int errs = rsDecodeWithFallback(l->rsSyms, 36, 20,
                                    l->erasures, l->nErasures);
    if (errs < 0) {
        l->badFrames++;
        return;
    }

    uint8_t hdu[15];
    packHexToBytes(l->rsSyms, 20, hdu);

    resetCallMeta(l);
    l->seenHdu = true;
    l->call.mfid = hdu[9];
    l->call.algId = hdu[10];
    l->call.keyId = (uint16_t)(((uint16_t)hdu[11] << 8) | hdu[12]);
    l->call.tgid  = (uint16_t)(((uint16_t)hdu[13] << 8) | hdu[14]);
    l->call.dst   = l->call.tgid;
    l->call.group = true;
    l->call.ids   = true;
    l->call.encrypted = p25_algid_is_enc(l->call.algId);
    l->call.encKnown = true;
    l->call.lateEntry = false;

    l->goodFrames++;

    struct p25Event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = P25_EV_HDU;
    ev.nac  = l->nac;
    ev.duid = P25_DUID_HDU;
    ev.call = l->call;
    emitEvent(l, &ev);
}

static void finishLduMeta(struct p25Link *l, bool isLdu2)
{
    int k = isLdu2 ? 16 : 12;
    int errs = rsDecodeWithFallback(l->rsSyms, 24, k,
                                    l->erasures, l->nErasures);
    if (errs < 0) {
        l->badFrames++;
        return;
    }

    l->goodFrames++;

    struct p25Event ev;
    memset(&ev, 0, sizeof(ev));
    ev.nac = l->nac;

    if (!isLdu2) {
        uint8_t lc[9];
        packHexToBytes(l->rsSyms, 12, lc);
        parseLcWord(l, lc);
        ev.type = P25_EV_LC;
        ev.duid = P25_DUID_LDU1;
        ev.call = l->call;
        emitEvent(l, &ev);
    } else {
        uint8_t ess[12];
        packHexToBytes(l->rsSyms, 16, ess);
        l->call.nac = l->nac;
        l->call.nacKnown = l->nacKnown;
        l->call.algId = ess[9];
        l->call.keyId = (uint16_t)(((uint16_t)ess[10] << 8) | ess[11]);
        l->call.encrypted = p25_algid_is_enc(l->call.algId);
        l->call.encKnown = true;

        ev.type = P25_EV_ES;
        ev.duid = P25_DUID_LDU2;
        ev.call = l->call;
        emitEvent(l, &ev);
    }
}

static void finishTdulp(struct p25Link *l)
{
    int errs = rsDecodeWithFallback(l->rsSyms, 24, 12,
                                    l->erasures, l->nErasures);
    if (errs >= 0) {
        uint8_t lc[9];
        packHexToBytes(l->rsSyms, 12, lc);
        parseLcWord(l, lc);
        l->goodFrames++;

        struct p25Event lcEv;
        memset(&lcEv, 0, sizeof(lcEv));
        lcEv.type = P25_EV_LC;
        lcEv.nac  = l->nac;
        lcEv.duid = P25_DUID_TDULC;
        lcEv.call = l->call;
        emitEvent(l, &lcEv);
    } else {
        l->badFrames++;
    }

    struct p25Event tduEv;
    memset(&tduEv, 0, sizeof(tduEv));
    tduEv.type = P25_EV_TDU;
    tduEv.nac  = l->nac;
    tduEv.duid = P25_DUID_TDULC;
    tduEv.call = l->call;
    emitEvent(l, &tduEv);

    resetCallMeta(l);
}

static enum p25DemodAction handleNid(struct p25Link *l, uint8_t dibit)
{
    l->nidRaw = (l->nidRaw << 2) | (uint64_t)(dibit & 3u);
    if (++l->nidDibit < 32u)
        return P25_DEMOD_CONTINUE;

    /* Ignore wire bit 63 (LSB of nidRaw); decode BCH(63,16,23) on bits 62..0 */
    uint16_t nidWord = 0u;
    int errs = p25_bchDecode(l->nidRaw >> 1, &nidWord);
    if (errs < 0) {
        l->badFrames++;
        l->state = LINK_IDLE;
        return P25_DEMOD_ABORT;
    }

    l->nac = (uint16_t)((nidWord >> 4) & 0xFFFu);
    l->nacKnown = true;
    l->duid = (uint8_t)(nidWord & 0x0Fu);
    l->call.nac = l->nac;
    l->call.nacKnown = true;

    l->dataDibit = 0u;
    l->bitAcc = 0u;
    l->bitCount = 0u;
    l->symIdx = 0u;
    l->nErasures = 0u;
    l->blockIdx = 0u;
    l->blockGood = false;

    switch (l->duid) {
        case P25_DUID_HDU:
            /* Clear any prior call's encKnown/algId immediately so a failed
             * HDU RS decode cannot inherit clear-call state into LDU1/LDU2 */
            resetCallMeta(l);
            l->state = LINK_HDU;
            return P25_DEMOD_CONTINUE;

        case P25_DUID_TDU: {
            l->goodFrames++;
            struct p25Event ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = P25_EV_TDU;
            ev.nac  = l->nac;
            ev.duid = P25_DUID_TDU;
            ev.call = l->call;
            emitEvent(l, &ev);
            resetCallMeta(l);
            return enterDrain(l);
        }

        case P25_DUID_LDU1:
            l->state = LINK_LDU1;
            l->lsdBits = 0u;
            return P25_DEMOD_CONTINUE;

        case P25_DUID_TSDU:
            l->state = LINK_TSDU;
            return P25_DEMOD_CONTINUE;

        case P25_DUID_LDU2:
            l->state = LINK_LDU2;
            l->lsdBits = 0u;
            return P25_DEMOD_CONTINUE;

        case P25_DUID_PDU:
            l->state = LINK_PDU_HDR;
            l->mbtBlocks = 0u;
            return P25_DEMOD_CONTINUE;

        case P25_DUID_TDULC:
            l->state = LINK_TDULC;
            return P25_DEMOD_CONTINUE;

        default:
            l->badFrames++;
            l->state = LINK_IDLE;
            return P25_DEMOD_ABORT;
    }
}

static enum p25DemodAction handleHdu(struct p25Link *l, uint8_t dibit)
{
    l->bitAcc = (l->bitAcc << 2) | (uint32_t)(dibit & 3u);
    l->bitCount += 2u;
    if (l->bitCount == 18u) {
        uint8_t d6 = 0u;
        int errs = p25_golay18Decode(l->bitAcc & 0x3FFFFu, &d6);
        if (errs < 0) {
            l->rsSyms[l->symIdx] = (uint8_t)((l->bitAcc >> 12) & 0x3Fu);
            l->erasures[l->nErasures++] = l->symIdx;
        } else {
            l->rsSyms[l->symIdx] = d6;
        }
        l->symIdx++;
        l->bitAcc = 0u;
        l->bitCount = 0u;
    }

    if (++l->dataDibit == 324u) {
        finishHdu(l);
        return enterDrain(l);
    }

    return P25_DEMOD_CONTINUE;
}

static enum p25DemodAction handleTdulp(struct p25Link *l, uint8_t dibit)
{
    l->bitAcc = (l->bitAcc << 2) | (uint32_t)(dibit & 3u);
    l->bitCount += 2u;
    if (l->bitCount == 24u) {
        uint16_t d12 = 0u;
        int errs = p25_golay24Decode(l->bitAcc & 0xFFFFFFu, &d12);
        if (errs < 0) {
            uint16_t raw12 = (uint16_t)((l->bitAcc >> 12) & 0xFFFu);
            l->rsSyms[l->symIdx]     = (uint8_t)((raw12 >> 6) & 0x3Fu);
            l->rsSyms[l->symIdx + 1] = (uint8_t)(raw12 & 0x3Fu);
            l->erasures[l->nErasures++] = l->symIdx;
            l->erasures[l->nErasures++] = (uint8_t)(l->symIdx + 1u);
        } else {
            l->rsSyms[l->symIdx]     = (uint8_t)((d12 >> 6) & 0x3Fu);
            l->rsSyms[l->symIdx + 1] = (uint8_t)(d12 & 0x3Fu);
        }
        l->symIdx += 2u;
        l->bitAcc = 0u;
        l->bitCount = 0u;
    }

    if (++l->dataDibit == 144u) {
        finishTdulp(l);
        return enterDrain(l);
    }

    return P25_DEMOD_CONTINUE;
}

static enum p25DemodAction handleLdu(struct p25Link *l, uint8_t dibit,
                                     uint8_t msbConf, uint8_t lsbConf,
                                     bool isLdu2)
{
    uint16_t d = l->dataDibit++;

    if (d < 72u) {
        /* VC1 */
        feedImbeDibit(l, (int)d, dibit, msbConf, lsbConf);
    } else if (d < 624u) {
        /* 6 x (VC 72d + Hamming block 20d = 92d): VC2..VC7 and G0..G5 */
        uint16_t rel = (uint16_t)(d - 72u);
        uint16_t off = (uint16_t)(rel % 92u);
        if (off < 72u) {
            feedImbeDibit(l, (int)off, dibit, msbConf, lsbConf);
        } else {
            l->bitAcc = (l->bitAcc << 2) | (uint32_t)(dibit & 3u);
            l->bitCount += 2u;
            if (l->bitCount == 10u) {
                uint8_t d6 = 0u;
                int errs = p25_hamming10Decode((uint16_t)(l->bitAcc & 0x3FFu),
                                               &d6);
                if (errs < 0) {
                    l->rsSyms[l->symIdx] = (uint8_t)((l->bitAcc >> 4) & 0x3Fu);
                    l->erasures[l->nErasures++] = l->symIdx;
                } else {
                    l->rsSyms[l->symIdx] = d6;
                }
                l->symIdx++;
                l->bitAcc = 0u;
                l->bitCount = 0u;

                if (l->symIdx == 24u)
                    finishLduMeta(l, isLdu2);
            }
        }
    } else if (d < 696u) {
        /* VC8 */
        feedImbeDibit(l, (int)(d - 624u), dibit, msbConf, lsbConf);
    } else if (d < 712u) {
        /* LSD: 16 dibits = 2 x Cyclic(16,8,5) */
        l->lsdBits = (l->lsdBits << 2) | (uint32_t)(dibit & 3u);
        if (d == 711u) {
            uint8_t b0 = 0u;
            uint8_t b1 = 0u;
            int e0 = p25_cyclic16Decode((uint16_t)(l->lsdBits >> 16), &b0);
            int e1 = p25_cyclic16Decode((uint16_t)(l->lsdBits & 0xFFFFu), &b1);
            if (e0 >= 0 && e1 >= 0) {
                l->lsd[0] = b0;
                l->lsd[1] = b1;
                l->lsdValid = true;
            } else {
                l->lsdValid = false;
            }
        }
    } else {
        /* VC9 (712..783) */
        feedImbeDibit(l, (int)(d - 712u), dibit, msbConf, lsbConf);
        if (d == 783u)
            return enterDrain(l);
    }

    return P25_DEMOD_CONTINUE;
}

static enum p25DemodAction handleTsdu(struct p25Link *l, float softSym)
{
    l->trellisSyms[l->dataDibit++] = softSym;
    if (l->dataDibit < 98u)
        return P25_DEMOD_CONTINUE;

    uint8_t tsbk[12];
    p25_trellisDecodeSoft(l->trellisSyms, tsbk);

    uint16_t calc = p25_crc16(tsbk, 10u);
    uint16_t rx   = (uint16_t)(((uint16_t)tsbk[10] << 8) | tsbk[11]);

    if (calc == rx) {
        l->tsbkGood++;
        if (!l->blockGood) {
            l->blockGood = true;
            l->goodFrames++;
        }

        struct p25Event ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = P25_EV_TSBK;
        ev.nac  = l->nac;
        ev.duid = P25_DUID_TSDU;
        ev.call.nac = l->nac;
        ev.call.nacKnown = l->nacKnown;
        memcpy(ev.tsbk, tsbk, 12u);
        emitEvent(l, &ev);

        bool lastBlock = (tsbk[0] & 0x80u) != 0u;
        l->blockIdx++;
        if (lastBlock || l->blockIdx >= 3u)
            return enterDrain(l);

        l->dataDibit = 0u;
        return P25_DEMOD_CONTINUE;
    }

    l->tsbkBad++;
    if (!l->blockGood)
        l->badFrames++;
    return enterDrain(l);
}

static enum p25DemodAction handlePduHdr(struct p25Link *l, float softSym)
{
    l->trellisSyms[l->dataDibit++] = softSym;
    if (l->dataDibit < 98u)
        return P25_DEMOD_CONTINUE;

    uint8_t hdr[12];
    p25_trellisDecodeSoft(l->trellisSyms, hdr);

    uint16_t calc = p25_crc16(hdr, 10u);
    uint16_t rx   = (uint16_t)(((uint16_t)hdr[10] << 8) | hdr[11]);
    if (calc != rx) {
        l->badFrames++;
        l->state = LINK_IDLE;
        return P25_DEMOD_ABORT;
    }

    /* Check unconfirmed AMBT trunking header */
    bool unconfirmed = (hdr[0] & 0x40u) == 0u;
    uint8_t fmt      = hdr[0] & 0x1Fu;
    uint8_t sap      = hdr[1] & 0x3Fu;
    uint8_t blocks   = hdr[6] & 0x7Fu;

    if (!unconfirmed || fmt != 0x17u || sap != 0x3Du
        || blocks < 1u || blocks > 3u) {
        l->state = LINK_IDLE;
        return P25_DEMOD_ABORT;
    }

    memcpy(l->mbtHdr, hdr, 12u);
    memset(l->mbtData, 0, sizeof(l->mbtData));
    l->mbtBlocks = blocks;
    l->blockIdx = 0u;
    l->dataDibit = 0u;
    l->state = LINK_PDU_DATA;
    return P25_DEMOD_CONTINUE;
}

static enum p25DemodAction handlePduData(struct p25Link *l, float softSym)
{
    l->trellisSyms[l->dataDibit++] = softSym;
    if (l->dataDibit < 98u)
        return P25_DEMOD_CONTINUE;

    p25_trellisDecodeSoft(l->trellisSyms, &l->mbtData[l->blockIdx * 12u]);
    l->blockIdx++;
    l->dataDibit = 0u;

    if (l->blockIdx < l->mbtBlocks)
        return P25_DEMOD_CONTINUE;

    /* Verify MSB-first non-reflected CRC-32 over data blocks only */
    size_t totalBytes = (size_t)l->mbtBlocks * 12u;
    size_t dataBytes  = totalBytes - 4u;
    uint32_t calc = p25_crc32(l->mbtData, dataBytes);
    uint32_t rx   = ((uint32_t)l->mbtData[dataBytes]     << 24)
                  | ((uint32_t)l->mbtData[dataBytes + 1] << 16)
                  | ((uint32_t)l->mbtData[dataBytes + 2] << 8)
                  |  (uint32_t)l->mbtData[dataBytes + 3];

    if (calc == rx) {
        l->goodFrames++;
        struct p25Event ev;
        memset(&ev, 0, sizeof(ev));
        ev.type      = P25_EV_MBT;
        ev.nac       = l->nac;
        ev.duid      = P25_DUID_PDU;
        ev.call.nac  = l->nac;
        ev.call.nacKnown = l->nacKnown;
        memcpy(ev.mbtHdr, l->mbtHdr, 12u);
        memcpy(ev.mbtData, l->mbtData, totalBytes);
        ev.mbtBlocks = l->mbtBlocks;
        emitEvent(l, &ev);
    } else {
        l->badFrames++;
    }

    return enterDrain(l);
}

void p25Link_onSync(struct p25Link *l)
{
    initImbeTables();

    l->wireDibit = 24u; /* FS occupied wire dibits 0..23 */
    l->state = LINK_NID;
    l->nidDibit = 0u;
    l->nidRaw = 0ULL;
    l->dataDibit = 0u;
    l->blockIdx = 0u;
    l->blockGood = false;
}

enum p25DemodAction p25Link_feedSymbol(struct p25Link *l, uint8_t dibit,
                                       float softSym, uint8_t msbConf,
                                       uint8_t lsbConf)
{
    uint16_t pos = l->wireDibit++;

    /*
     * Drain trailing pad dibits (and final status symbol) up to the next
     * 36-wire-dibit boundary before returning P25_DEMOD_FRAME_DONE.
     */
    if (l->state == LINK_DRAIN) {
        if ((l->wireDibit % 36u) == 0u) {
            l->state = LINK_IDLE;
            return P25_DEMOD_FRAME_DONE;
        }
        return P25_DEMOD_CONTINUE;
    }

    /* Strip status symbol at every wireDibit % 36 == 35 (TIA-102.BAAA §7.2) */
    if ((pos % 36u) == 35u)
        return P25_DEMOD_CONTINUE;

    switch (l->state) {
        case LINK_NID:
            return handleNid(l, dibit);
        case LINK_HDU:
            return handleHdu(l, dibit);
        case LINK_LDU1:
            return handleLdu(l, dibit, msbConf, lsbConf, false);
        case LINK_LDU2:
            return handleLdu(l, dibit, msbConf, lsbConf, true);
        case LINK_TSDU:
            return handleTsdu(l, softSym);
        case LINK_PDU_HDR:
            return handlePduHdr(l, softSym);
        case LINK_PDU_DATA:
            return handlePduData(l, softSym);
        case LINK_TDULC:
            return handleTdulp(l, dibit);
        default:
            return P25_DEMOD_ABORT;
    }
}

static void demodOnSync(void *ctx)
{
    struct p25Link *l = (struct p25Link *)ctx;
    bool wasLocked = l->locked;

    l->locked = true;
    l->inverted = l->demod.inverted;
    p25Link_onSync(l);

    if (!wasLocked) {
        struct p25Event ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = P25_EV_LOCK;
        ev.nac  = l->nac;
        ev.call = l->call;
        emitEvent(l, &ev);
    }
}

static enum p25DemodAction demodOnSymbol(uint8_t dibit, float softSym,
                                         uint8_t msbConf, uint8_t lsbConf,
                                         void *ctx)
{
    struct p25Link *l = (struct p25Link *)ctx;
    l->symbolError = l->demod.symbolError;
    return p25Link_feedSymbol(l, dibit, softSym, msbConf, lsbConf);
}

static void demodOnLost(void *ctx)
{
    struct p25Link *l = (struct p25Link *)ctx;

    l->locked = false;
    l->symbolError = 0u;
    l->state = LINK_IDLE;
    resetCallMeta(l);

    struct p25Event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = P25_EV_LOST;
    ev.nac  = l->nac;
    ev.call = l->call;
    emitEvent(l, &ev);
}

void p25Link_init(struct p25Link *l, p25LinkEventFn onEvent,
                  p25LinkImbeFn onImbe, void *ctx)
{
    initImbeTables();
    memset(l, 0, sizeof(*l));
    l->onEvent = onEvent;
    l->onImbe = onImbe;
    l->ctx = ctx;
    l->call.algId = 0x80u;
    p25Demod_init(&l->demod, demodOnSync, demodOnSymbol, demodOnLost, l);
}

void p25Link_reset(struct p25Link *l)
{
    p25LinkEventFn onEvent = l->onEvent;
    p25LinkImbeFn onImbe = l->onImbe;
    void *ctx = l->ctx;

    p25Link_init(l, onEvent, onImbe, ctx);
}

void p25Link_feed(struct p25Link *l, const int16_t *samples, size_t count)
{
    p25Demod_process(&l->demod, samples, count);
    l->locked = l->demod.locked;
    l->inverted = l->demod.inverted;
    l->symbolError = l->demod.symbolError;
}
