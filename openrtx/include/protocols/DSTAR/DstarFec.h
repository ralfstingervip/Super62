/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_DSTAR_FEC_H
#define OPENRTX_DSTAR_FEC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * D-STAR DV (JARL D-STAR Standard) Forward Error Correction, interleaving,
 * scrambling, CRC-16-CCITT, and framing constants.
 */

#define DSTAR_HDR_BYTES       41u
#define DSTAR_HDR_BITS        660u
#define DSTAR_DV_VOICE_BYTES  9u
#define DSTAR_DV_SLOW_BYTES   3u
#define DSTAR_DV_FRAME_BYTES  12u
#define DSTAR_DV_FRAME_BITS   96u
#define DSTAR_SUPERFRAME_LEN  21u

/** Slow-data 3-byte repeating XOR scrambler mask { 0x70, 0x4F, 0x93 }. */
extern const uint8_t dstarSlowScramble[DSTAR_DV_SLOW_BYTES];

/** Unscrambled 3-byte Data Sync carried in frame 0 of each 21-frame superframe. */
extern const uint8_t dstarDataSync[DSTAR_DV_SLOW_BYTES];

/** 6-byte End-of-TX terminator pattern (LSB-first on air: 0xAAAAAAAA135E). */
extern const uint8_t dstarEotSync[6];

/** Standard 9-byte D-STAR AMBE 3600x2400 silence frame. */
extern const uint8_t dstarSilenceAmbe[DSTAR_DV_VOICE_BYTES];

/**
 * \brief Compute D-STAR CRC-16-CCITT (X.25 / reflected).
 *
 * Poly 0x8408 (bit-reversed 0x1021), init 0xFFFF, final XOR 0xFFFF,
 * LSB-first per byte (matches MMDVMHost CCRC::addCCITT161 / checkCCITT161).
 * Standard test vector: "123456789" -> 0x906E.
 *
 * @param data: input byte buffer.
 * @param len: number of bytes.
 * @return 16-bit CRC value.
 */
uint16_t dstarFec_crc16(const uint8_t *data, size_t len);

/**
 * \brief Verify a little-endian CRC-16-CCITT suffix (bytes len-2, len-1).
 *
 * @param data: buffer containing payload followed by 2-byte little-endian CRC.
 * @param lenWithCrc: total buffer length in bytes (must be >= 2).
 * @return true if the CRC matches.
 */
bool dstarFec_crc16Check(const uint8_t *data, size_t lenWithCrc);

/**
 * \brief Compute and append a little-endian CRC-16-CCITT suffix in-place.
 *
 * Writes the CRC over the first (lenWithCrc - 2) bytes into the final 2 bytes.
 *
 * @param data: buffer of length lenWithCrc (must be >= 2).
 * @param lenWithCrc: total buffer length including the 2 CRC bytes.
 */
void dstarFec_addCrc16(uint8_t *data, size_t lenWithCrc);

/**
 * \brief Scramble or descramble a 660-bit D-STAR header in-place.
 *
 * Uses the JARL D-STAR 7-bit LFSR x^7 + x^4 + 1 initialized to 0x7F.
 *
 * @param bits660: 660 hard bits (0 or 1 per byte), modified in-place.
 */
void dstarFec_scrambleHeader(uint8_t bits660[DSTAR_HDR_BITS]);

/**
 * \brief Descramble 660 soft header bits in-place.
 *
 * Negates soft bits where the PN7 scrambler bit is 1.
 *
 * @param soft660: 660 signed soft bits (-127 = confident 0, +127 = confident 1).
 */
void dstarFec_descrambleHeaderSoft(int8_t soft660[DSTAR_HDR_BITS]);

/**
 * \brief Interleave 660 convolutionally coded header bits (JARL 24x28 matrix).
 *
 * Places coded bit k into row (k % 24), col (k / 24) — 12 rows of 28 bits
 * followed by 12 rows of 27 bits — and reads out row by row.
 *
 * @param in660: 660 coded bits.
 * @param out660: 660 interleaved bits (must not alias in660).
 */
void dstarFec_interleaveHeader(const uint8_t in660[DSTAR_HDR_BITS],
                               uint8_t out660[DSTAR_HDR_BITS]);

/**
 * \brief Deinterleave 660 soft header bits (inverse of JARL 24x28 matrix).
 *
 * @param in660: 660 received interleaved soft bits.
 * @param out660: 660 deinterleaved soft bits (must not alias in660).
 */
void dstarFec_deinterleaveHeaderSoft(const int8_t in660[DSTAR_HDR_BITS],
                                     int8_t out660[DSTAR_HDR_BITS]);

/**
 * \brief K=3 rate-1/2 convolutional encoder for a 41-byte D-STAR header.
 *
 * Encodes 328 header bits (LSB-first per byte) plus 2 zero flush bits using
 * g1 = d ^ d1 ^ d2 (0b111) and g2 = d ^ d2 (0b101) -> 660 coded bits.
 *
 * @param hdr41: 41-byte radio header.
 * @param coded660: output 660 coded bits (0 or 1 per byte).
 */
void dstarFec_convEncodeHeader(const uint8_t hdr41[DSTAR_HDR_BYTES],
                               uint8_t coded660[DSTAR_HDR_BITS]);

/**
 * \brief K=3 rate-1/2 soft-decision Viterbi decoder for a 41-byte header.
 *
 * @param soft660: 660 deinterleaved, descrambled soft bits (-127..+127).
 * @param hdr41: output 41-byte radio header (LSB-first packing).
 */
void dstarFec_viterbiDecodeHeader(const int8_t soft660[DSTAR_HDR_BITS],
                                  uint8_t hdr41[DSTAR_HDR_BYTES]);

/**
 * \brief Full D-STAR header TX FEC pipeline (conv -> interleave -> scramble).
 *
 * @param hdr41: 41-byte radio header (with CRC-16 already in bytes 39..40).
 * @param bits660: output 660 wire bits ready for GMSK transmission.
 */
void dstarFec_encodeHeader(const uint8_t hdr41[DSTAR_HDR_BYTES],
                           uint8_t bits660[DSTAR_HDR_BITS]);

/**
 * \brief Full D-STAR header RX FEC pipeline (descramble -> deinterleave ->
 *        soft Viterbi -> CRC-16 check).
 *
 * @param soft660: 660 received soft bits (-127 = confident 0, +127 = confident 1).
 * @param hdr41: output 41-byte decoded header.
 * @return true if the decoded header passes the CRC-16-CCITT check.
 */
bool dstarFec_decodeHeader(const int8_t soft660[DSTAR_HDR_BITS],
                           uint8_t hdr41[DSTAR_HDR_BYTES]);

/**
 * \brief Scramble or descramble 3 slow-data bytes with { 0x70, 0x4F, 0x93 }.
 *
 * @param slow3: 3-byte slow-data slice, modified in-place.
 */
void dstarFec_scrambleSlowData(uint8_t slow3[DSTAR_DV_SLOW_BYTES]);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_DSTAR_FEC_H */
