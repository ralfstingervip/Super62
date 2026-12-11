/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_P25_FEC_H
#define OPENRTX_P25_FEC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * P25 Phase 1 Forward Error Correction suite (TIA-102.BAAA):
 *   - GF(64) arithmetic (primitive poly x^6 + x + 1, 0x43)
 *   - BCH(63,16,23) for Network Identifier (NID)
 *   - Extended Golay(24,12,8) and Shortened Golay(18,6,8)
 *   - Shortened Hamming(10,6,3) for LDU1/LDU2 LC and ESS
 *   - Shortened Cyclic(16,8,5) for LDU1/LDU2 Low-Speed Data
 *   - Unified Reed-Solomon over GF(64) (fcr=1) with erasure support
 *   - CRC-16-CCITT (TSBK / PDU header) and MSB-first CRC-32 (AMBT PDU)
 *   - 1/2-Rate Trellis coder/Viterbi decoder + 98-dibit block interleaver
 */

/* GF(64) tables (primitive poly 0x43, alpha = 2) */
extern const uint8_t p25_gf64Exp[128];
extern const uint8_t p25_gf64Log[64];

uint8_t p25_gf64Mul(uint8_t a, uint8_t b);
uint8_t p25_gf64Div(uint8_t a, uint8_t b);
uint8_t p25_gf64Inv(uint8_t a);

/**
 * BCH(63,16,23) encoder (generator poly 0xCD930BDD3B2B).
 * Returns 63-bit codeword in bits 62..0 (bits 62..47 = data16,
 * bits 46..0 = parity, bit 63 = 0).
 */
uint64_t p25_bchEncode(uint16_t data16);

/**
 * BCH(63,16,23) decoder over bits 62..0 (bit 63 is ignored).
 * Corrects up to t = 11 bit errors.
 * Returns number of corrected bit errors (0..11), or -1 on failure.
 */
int p25_bchDecode(uint64_t word64, uint16_t *outData16);

/**
 * Extended Golay(24,12,8) encoder (parent Golay(23,12) poly 0xC75 + even
 * overall parity bit at LSB bit 0).
 */
uint32_t p25_golay24Encode(uint16_t data12);

/**
 * Extended Golay(24,12,8) decoder.
 * Corrects up to 3 bit errors; detects 4-bit errors.
 * Returns number of corrected bit errors (0..3), or -1 on failure.
 */
int p25_golay24Decode(uint32_t cw24, uint16_t *outData12);

/**
 * Shortened Golay(18,6,8) encoder (top 6 data bits of Golay(24,12) are 0).
 */
uint32_t p25_golay18Encode(uint8_t data6);

/**
 * Shortened Golay(18,6,8) decoder.
 * Corrects up to 3 bit errors; rejects codewords outside the 6-bit subspace.
 * Returns number of corrected bit errors (0..3), or -1 on failure.
 */
int p25_golay18Decode(uint32_t cw18, uint8_t *outData6);

/**
 * Shortened Hamming(10,6,3) encoder (TIA-102.BAAA §7.4 parity matrix).
 * Bits 9..4 = data6, bits 3..0 = parity4.
 */
uint16_t p25_hamming10Encode(uint8_t data6);

/**
 * Shortened Hamming(10,6,3) decoder.
 * Corrects 1 bit error; flags uncorrectable errors as -1 (erasure for RS).
 * Returns 0 or 1 on success, or -1 on uncorrectable error.
 */
int p25_hamming10Decode(uint16_t cw10, uint8_t *outData6);

/**
 * Shortened Cyclic(16,8,5) encoder (generator poly 0x139).
 * Bits 15..8 = data8, bits 7..0 = parity8.
 */
uint16_t p25_cyclic16Encode(uint8_t data8);

/**
 * Shortened Cyclic(16,8,5) decoder.
 * Corrects up to 2 bit errors.
 * Returns 0..2 on success, or -1 on uncorrectable error.
 */
int p25_cyclic16Decode(uint16_t cw16, uint8_t *outData8);

/**
 * Reed-Solomon encoder over GF(64) with fcr = 1.
 * Data symbols occupy cw[0..k-1]; n-k parity symbols are written to
 * cw[k..n-1]. Supports RS(36,20,17), RS(24,12,13), RS(24,16,9).
 */
void p25_rsEncode(uint8_t *cw, int n, int k);

/**
 * Reed-Solomon decoder over GF(64) with fcr = 1 and erasure support.
 * Corrects errors and erasures satisfying 2*e + v <= n - k.
 * erasures[0..nErasures-1] holds symbol indices in 0..n-1 (may be NULL).
 * Returns number of corrected symbols (>= 0), or -1 on failure.
 */
int p25_rsDecode(uint8_t *cw, int n, int k,
                 const uint8_t *erasures, int nErasures);

/**
 * P25 CRC-16-CCITT (poly 0x1021, init 0x0000, xorout 0xFFFF, MSB-first).
 */
uint16_t p25_crc16(const uint8_t *data, size_t len);

/**
 * P25 AMBT PDU CRC-32 (poly 0x04C11DB7, init 0x00000000, xorout 0xFFFFFFFF,
 * MSB-first non-reflected).
 */
uint32_t p25_crc32(const uint8_t *data, size_t len);

/**
 * 1/2-Rate Trellis encoder + 98-dibit block interleaver (TIA-102.BAAA
 * Tables 7.1-7.3). Encodes 12 bytes (48 dibits + 1 flush dibit) into 98
 * interleaved wire dibits (values 0..3).
 */
void p25_trellisEncode(const uint8_t in12[12], uint8_t outDibits[98]);

/**
 * 1/2-Rate Trellis soft-decision Viterbi decoder + 98-dibit deinterleaver.
 * inSyms[98] contains normalized C4FM symbols (ideal levels: 0->+1/3,
 * 1->+1, 2->-1/3, 3->-1). Decodes 12 bytes into out12[12].
 * Returns true on success.
 */
bool p25_trellisDecodeSoft(const float inSyms[98], uint8_t out12[12]);

/**
 * 1/2-Rate Trellis hard-decision Viterbi decoder + 98-dibit deinterleaver.
 * inDibits[98] contains wire dibits (values 0..3).
 * Returns true on success.
 */
bool p25_trellisDecodeHard(const uint8_t inDibits[98], uint8_t out12[12]);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_P25_FEC_H */
