/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_YSF_FEC_H
#define OPENRTX_YSF_FEC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Yaesu System Fusion (YSF) Forward Error Correction, interleaving,
 * whitening, FICH/DCH codecs, and voice-channel (VD1/VD2/VFR) unpackers.
 */

/* Frame Indicator (FICH FI field) */
#define YSF_FI_HEADER   0u
#define YSF_FI_COMM     1u
#define YSF_FI_TERM     2u
#define YSF_FI_TEST     3u

/* Data Type (FICH DT field) */
#define YSF_DT_VD1      0u
#define YSF_DT_DATA_FR  1u
#define YSF_DT_VD2      2u
#define YSF_DT_VOICE_FR 3u

/* Call Mode (FICH CM field) */
#define YSF_CM_GROUP    0u
#define YSF_CM_NODE_ID  1u
#define YSF_CM_INDIV    2u
#define YSF_CM_RADIO_ID 3u

/**
 * PN9 whitening sequence (x^9 + x^5 + 1, init 0x1C9), 20 bytes.
 */
extern const uint8_t ysfWhitening[20];

/**
 * Decoded YSF Frame Information Channel (FICH).
 */
struct ysfFich {
    uint8_t fi;     /**< Frame Indicator (YSF_FI_*) */
    uint8_t cs;     /**< Call Sign Type */
    uint8_t cm;     /**< Call Mode (YSF_CM_*) */
    uint8_t bn;     /**< Block Number (0..3) */
    uint8_t bt;     /**< Block Total (0..3) */
    uint8_t fn;     /**< Frame Number (0..7) */
    uint8_t ft;     /**< Frame Total (0..7) */
    uint8_t dev;    /**< Deviation flag (0=wide, 1=narrow) */
    uint8_t mr;     /**< Message Path / Radio Type (0..7) */
    uint8_t voip;   /**< VoIP / Internet path flag */
    uint8_t dt;     /**< Data Type (YSF_DT_*) */
    uint8_t sql;    /**< Squelch Type flag (DG-ID active) */
    uint8_t sq;     /**< Squelch Code / DG-ID (0..99) */
    uint8_t raw[4]; /**< Raw 32-bit FICH payload bytes */
};

/**
 * Soft-decision bit with exact binary layout match to mbelib-neo's
 * mbe_soft_bit ({ uint8_t bit; uint8_t reliability; }).
 */
struct ysfSoftBit {
    uint8_t bit;  /**< Hard decision (0 or 1) */
    uint8_t conf; /**< Reliability (0=uncertain, 255=confident) */
};

/**
 * \brief Compute YSF CRC-16/GSM (CCITT162).
 *
 * Poly 0x1021, init 0x0000, MSB-first, xorout 0xFFFF.
 * Self-test vector: "123456789" -> 0xCE3C.
 *
 * @param data: input byte buffer.
 * @param len: number of bytes.
 * @return 16-bit CRC value.
 */
uint16_t ysf_crc16(const uint8_t *data, size_t len);

/**
 * \brief Verify a big-endian CRC-16/GSM suffix.
 *
 * @param data: buffer containing payload followed by 2-byte big-endian CRC.
 * @param lenWithCrc: total length in bytes (must be >= 2).
 * @return true if CRC matches.
 */
bool ysf_crc16Check(const uint8_t *data, size_t lenWithCrc);

/**
 * \brief Extended Golay(24,12,8) encoder (poly 0xC75 + even overall parity).
 *
 * Data occupies bits [23:12] MSB-first; 11-bit remainder occupies [11:1];
 * overall even parity occupies bit [0].
 *
 * @param data12: 12-bit input word (lower 12 bits used).
 * @return 24-bit codeword.
 */
uint32_t ysf_golay2412Encode(uint16_t data12);

/**
 * \brief Extended Golay(24,12,8) decoder.
 *
 * Corrects up to 3 bit errors; detects uncorrectable 4-bit patterns.
 *
 * @param cw24: 24-bit received codeword.
 * @param data12: optional output for decoded 12-bit data word.
 * @param errors: optional output for corrected bit error count (0..3).
 * @return true if decoded, false if uncorrectable.
 */
bool ysf_golay2412Decode(uint32_t cw24, uint16_t *data12, uint8_t *errors);

/**
 * \brief YSF K=5 rate-1/2 convolutional encoder.
 *
 * Generator taps: s0 = d ^ d3 ^ d4 (MSB), s1 = d ^ d1 ^ d2 ^ d4 (LSB).
 *
 * @param inBytes: MSB-first packed input bytes (at least (nBits + 7) / 8 B).
 * @param nBits: number of input bits, including 4 zero flush bits.
 * @param outDibits: output array of nBits dibits (values 0..3).
 */
void ysf_convEncode(const uint8_t *inBytes, size_t nBits, uint8_t *outDibits);

/**
 * \brief YSF K=5 rate-1/2 soft-decision Viterbi decoder.
 *
 * Traces back from final state 0.
 *
 * @param softBits: 2 * nDibits soft bits in 0..255 (0=confident 0,
 *                  255=confident 1).
 * @param nDibits: number of coded dibits (up to 180).
 * @param outBytes: output buffer of at least (nDibits + 7) / 8 bytes,
 *                  packed MSB-first.
 */
void ysf_viterbiDecode(const uint8_t *softBits, size_t nDibits,
                       uint8_t *outBytes);

/**
 * \brief Decode a 100-dibit (200 soft-bit) YSF FICH block.
 *
 * Performs 20x5 deinterleaving, K=5 Viterbi decoding, 4x Golay(24,12,8)
 * decoding, CRC-16/GSM verification, and bitfield unpacking.
 *
 * @param softBits: 200 soft bits (0=confident 0, 255=confident 1).
 * @param out: optional destination for decoded FICH fields.
 * @return true if Golay and CRC checks pass.
 */
bool ysf_fichDecode(const uint8_t softBits[200], struct ysfFich *out);

/**
 * \brief Encode a YSF FICH struct into 100 interleaved wire dibits.
 *
 * @param in: source FICH fields.
 * @param outDibits: output array of 100 wire dibits (values 0..3).
 */
void ysf_fichEncode(const struct ysfFich *in, uint8_t outDibits[100]);

/**
 * \brief Decode a 180-dibit (360 soft-bit) Long DCH block into 20 bytes.
 *
 * Performs 20x9 deinterleaving, K=5 Viterbi decoding, CRC-16/GSM check
 * BEFORE de-whitening, then XORs bytes 0..19 with ysfWhitening[0..19].
 *
 * @param softBits: 360 soft bits (0=confident 0, 255=confident 1).
 * @param out20: decoded and de-whitened 20-byte DCH payload.
 * @return true if CRC-16 passes.
 */
bool ysf_dchLongDecode(const uint8_t softBits[360], uint8_t out20[20]);

/**
 * \brief Decode a 100-dibit (200 soft-bit) Short DCH block into 10 bytes.
 *
 * Performs 20x5 deinterleaving, K=5 Viterbi decoding, CRC-16/GSM check
 * BEFORE de-whitening, then XORs bytes 0..9 with ysfWhitening[0..9].
 *
 * @param softBits: 200 soft bits (0=confident 0, 255=confident 1).
 * @param out10: decoded and de-whitened 10-byte DCH payload.
 * @return true if CRC-16 passes.
 */
bool ysf_dchShortDecode(const uint8_t softBits[200], uint8_t out10[10]);

/**
 * \brief Decode a V/D Mode 2 (DT=2 / DN) 104-bit VCH block into AMBE+2
 *        parameter bits ambe_d[49].
 *
 * Performs 26x4 deinterleaving, PN9 de-whitening, soft tribit majority vote
 * on bits 0..26, and hard extraction on bits 27..48.
 *
 * @param softBits: 104 wire soft bits (0=confident 0, 255=confident 1).
 * @param ambe_d: output 49 AMBE 2450 parameter bits (0 or 1 per char).
 * @return count of disagreed tribits (0..27) plus pad-bit error (0..1).
 */
uint8_t ysf_vd2DecodeAmbe(const uint8_t softBits[104], char ambe_d[49]);

/**
 * \brief Unpack a V/D Mode 1 (DT=0 / DN1) 72-bit VCH block into soft
 *        AMBE 3600x2450 bitplanes using the DMR rW/rX/rY/rZ interleave table.
 *
 * @param softBits: 72 wire soft bits (0=confident 0, 255=confident 1).
 * @param ambeFr: output 4x24 soft bitplanes (layout matches mbe_soft_bit).
 */
void ysf_vd1UnpackAmbe(const uint8_t softBits[72],
                       struct ysfSoftBit ambeFr[4][24]);

/**
 * \brief Unpack a Voice FR (DT=3 / VW) 144-bit VCH block into soft
 *        IMBE 7200x4400 bitplanes using the P25 TIA-102.BABA §7.5 schedule.
 *
 * @param softBits: 144 wire soft bits (0=confident 0, 255=confident 1).
 * @param imbeFr: output 8x23 soft bitplanes (layout matches mbe_soft_bit).
 */
void ysf_vfrUnpackImbe(const uint8_t softBits[144],
                       struct ysfSoftBit imbeFr[8][23]);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_YSF_FEC_H */
