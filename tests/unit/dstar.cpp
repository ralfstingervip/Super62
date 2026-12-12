/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <random>
#include <string>
#include <vector>
#include "protocols/DSTAR/DstarDemod.h"
#include "protocols/DSTAR/DstarFec.h"
#include "protocols/DSTAR/DstarLink.h"
#include "protocols/DSTAR/DstarStatus.h"
#include "protocols/DSTAR/DstarTx.h"

namespace
{

struct dstarTxCall makeTestCall(const char *my, const char *my2,
                                const char *ur, const char *rpt1,
                                const char *rpt2, const char *text)
{
    struct dstarTxCall c;
    memset(&c, 0, sizeof(c));
    c.flag1 = 0x00u;
    c.flag2 = 0x00u;
    c.flag3 = 0x00u;
    dstarTx_callsign8(my, "N0CALL  ", c.my);
    dstarTx_ext4(my2, c.my2);
    dstarTx_callsign8(ur, "CQCQCQ  ", c.ur);
    dstarTx_callsign8(rpt1, "        ", c.rpt1);
    dstarTx_callsign8(rpt2, "        ", c.rpt2);
    dstarTx_text20(text, c.text);
    return c;
}

std::array<uint8_t, 9> makeVoicePattern(uint32_t seq)
{
    std::array<uint8_t, 9> out{};
    for (size_t i = 0u; i < 9u; i++)
        out[i] = (uint8_t)((seq * 29u + i * 17u + 0x35u) & 0xFFu);
    return out;
}

std::vector<int16_t> modulateStream(const std::vector<uint8_t> &bits,
                                    float dev = 12000.0f, float dcStart = 0.0f,
                                    float dcEnd = 0.0f, float noiseStd = 0.0f,
                                    size_t lead = 1200u, size_t tail = 1200u,
                                    unsigned seed = 42u)
{
    struct dstarMod mod;
    dstarMod_init(&mod, dev);

    std::vector<int16_t> modPcm(bits.size() * DSTAR_MOD_SPS, 0);
    if (!bits.empty())
        dstarMod_bits(&mod, bits.data(), bits.size(), modPcm.data());

    const size_t total = lead + modPcm.size() + tail;
    std::vector<int16_t> pcm(total, 0);

    std::mt19937 rng(seed);
    std::normal_distribution<double> gauss(0.0, 1.0);

    for (size_t n = 0u; n < total; n++) {
        double base = 0.0;
        if (n >= lead && n < lead + modPcm.size())
            base = (double)modPcm[n - lead];
        double t = (total > 1u) ? ((double)n / (double)(total - 1u)) : 0.0;
        double dc = (double)dcStart + t * (double)(dcEnd - dcStart);
        double v = base + dc + (double)noiseStd * gauss(rng);
        v = std::max(-32767.0, std::min(32767.0, v));
        pcm[n] = (int16_t)std::llround(v);
    }

    return pcm;
}

struct DstarHarness {
    struct dstarDemod demod;
    struct dstarLink  link;
    long long         nowMs     = 1000;
    bool              useStatus = false;

    std::vector<struct dstarCallInfo>    starts;
    std::vector<struct dstarCallInfo>    updates;
    std::vector<struct dstarCallInfo>    ends;
    std::vector<std::array<uint8_t, 9>>  voiceFrames;
    unsigned                             headerEvents = 0u;
    unsigned                             syncFrames   = 0u;
    unsigned                             eotEvents    = 0u;
    bool                                 sawInverted  = false;

    explicit DstarHarness(bool withStatus = false) : useStatus(withStatus)
    {
        if (useStatus) {
            dstarStatus_clear();
            dstarStatus_reset(439100000u);
        }

        struct dstarLinkCallbacks lcb;
        lcb.onVoice = [](const uint8_t ambe9[9], void *ctx) {
            auto *h = static_cast<DstarHarness *>(ctx);
            std::array<uint8_t, 9> f{};
            memcpy(f.data(), ambe9, 9u);
            h->voiceFrames.push_back(f);
        };
        lcb.onCallStart = [](const struct dstarCallInfo *c, void *ctx) {
            auto *h = static_cast<DstarHarness *>(ctx);
            h->starts.push_back(*c);
            if (h->useStatus)
                dstarStatus_callStart(c, h->nowMs);
        };
        lcb.onCallUpdate = [](const struct dstarCallInfo *c, void *ctx) {
            auto *h = static_cast<DstarHarness *>(ctx);
            h->updates.push_back(*c);
            if (h->useStatus)
                dstarStatus_callUpdate(c, h->nowMs);
        };
        lcb.onCallEnd = [](const struct dstarCallInfo *c, void *ctx) {
            auto *h = static_cast<DstarHarness *>(ctx);
            h->ends.push_back(*c);
            if (h->useStatus)
                dstarStatus_callEnd(h->nowMs, false);
        };
        dstarLink_init(&link, &lcb, this);

        struct dstarDemodCallbacks dcb;
        dcb.onHeader = [](const int8_t soft660[DSTAR_HDR_BITS],
                          uint16_t symErr, bool inverted, void *ctx) {
            (void)symErr;
            auto *h = static_cast<DstarHarness *>(ctx);
            h->headerEvents++;
            if (inverted)
                h->sawInverted = true;
            dstarLink_header(&h->link, soft660, h->nowMs);
            h->nowMs += 138;
        };
        dcb.onVoiceFrame = [](const uint8_t frame12[DSTAR_DV_FRAME_BYTES],
                              bool isSync, uint16_t symErr, bool inverted,
                              void *ctx) {
            (void)symErr;
            auto *h = static_cast<DstarHarness *>(ctx);
            if (isSync)
                h->syncFrames++;
            if (inverted)
                h->sawInverted = true;
            dstarLink_voiceFrame(&h->link, frame12, isSync, h->nowMs);
            h->nowMs += 20;
        };
        dcb.onEot = [](void *ctx) {
            auto *h = static_cast<DstarHarness *>(ctx);
            h->eotEvents++;
            dstarLink_eot(&h->link, h->nowMs);
        };
        dstarDemod_init(&demod, &dcb, this);
    }

    void feed(const std::vector<int16_t> &pcm)
    {
        for (size_t i = 0u; i < pcm.size(); i += 1440u) {
            size_t n = std::min<size_t>(1440u, pcm.size() - i);
            dstarDemod_feed(&demod, &pcm[i], n);
            if (useStatus) {
                dstarStatus_signal(dstarDemod_locked(&demod),
                                   dstarDemod_symbolError(&demod),
                                   dstarDemod_inverted(&demod),
                                   dstarLink_goodFrames(&link),
                                   dstarLink_badFrames(&link));
            }
        }
    }
};

} // namespace

/* =========================================================================
 * FEC Unit Tests
 * ========================================================================= */

TEST_CASE("D-STAR CRC-16-CCITT (X.25) test vector and header CRC check",
          "[dstar][fec]")
{
    const uint8_t vec[9] = { '1', '2', '3', '4', '5', '6', '7', '8', '9' };
    REQUIRE(dstarFec_crc16(vec, sizeof(vec)) == 0x906Eu);
    REQUIRE(dstarFec_crc16(nullptr, 5u) == 0x0000u);
    REQUIRE(dstarFec_crc16(vec, 0u) == 0x0000u);

    uint8_t msg[11];
    memcpy(msg, vec, 9u);
    dstarFec_addCrc16(msg, sizeof(msg));
    /* Stored little-endian: LSB first */
    REQUIRE(msg[9] == 0x6Eu);
    REQUIRE(msg[10] == 0x90u);
    REQUIRE(dstarFec_crc16Check(msg, sizeof(msg)));

    /* Flip every byte to ensure single-bit error detection */
    for (size_t i = 0u; i < sizeof(msg); i++) {
        uint8_t bad[11];
        memcpy(bad, msg, sizeof(msg));
        bad[i] ^= 0x08u;
        REQUIRE_FALSE(dstarFec_crc16Check(bad, sizeof(bad)));
    }

    /* Full 41-byte D-STAR radio header CRC */
    struct dstarTxCall call = makeTestCall("VE3ABC", "U62", "CQCQCQ",
                                           "VE3RPT B", "VE3RPT G",
                                           "Ultra 62 C62");
    uint8_t hdr[DSTAR_HDR_BYTES];
    dstarTx_buildHeaderBytes(hdr, &call);
    REQUIRE(dstarFec_crc16Check(hdr, DSTAR_HDR_BYTES));
    hdr[20] ^= 0x01u;
    REQUIRE_FALSE(dstarFec_crc16Check(hdr, DSTAR_HDR_BYTES));

    REQUIRE_FALSE(dstarFec_crc16Check(nullptr, 4u));
    REQUIRE_FALSE(dstarFec_crc16Check(msg, 1u));
}

TEST_CASE("D-STAR PN7 header scrambler matches slow-data mask {0x70, 0x4F, 0x93}",
          "[dstar][fec]")
{
    uint8_t zeros[DSTAR_HDR_BITS];
    memset(zeros, 0, sizeof(zeros));
    dstarFec_scrambleHeader(zeros);

    /* First 24 bits of x^7 + x^4 + 1 (init 0x7F), packed LSB-first */
    uint8_t b[3] = { 0u, 0u, 0u };
    for (size_t i = 0u; i < 24u; i++) {
        if (zeros[i] != 0u)
            b[i >> 3] |= (uint8_t)(1u << (i & 7u));
    }
    REQUIRE(b[0] == 0x70u);
    REQUIRE(b[1] == 0x4Fu);
    REQUIRE(b[2] == 0x93u);

    /* Slow-data idle 0x66 scrambled -> {0x16, 0x29, 0xF5} */
    uint8_t slow[3] = { 0x66u, 0x66u, 0x66u };
    dstarFec_scrambleSlowData(slow);
    REQUIRE(slow[0] == 0x16u);
    REQUIRE(slow[1] == 0x29u);
    REQUIRE(slow[2] == 0xF5u);
    dstarFec_scrambleSlowData(slow);
    REQUIRE(slow[0] == 0x66u);
    REQUIRE(slow[1] == 0x66u);
    REQUIRE(slow[2] == 0x66u);
}

TEST_CASE("D-STAR header FEC, 24x28 interleaver, and soft Viterbi error correction",
          "[dstar][fec]")
{
    struct dstarTxCall call = makeTestCall("K1ABC", "C62", "CQCQCQ",
                                           "W1XYZ  C", "W1XYZ  G",
                                           "Hello D-STAR");
    uint8_t hdr[DSTAR_HDR_BYTES];
    dstarTx_buildHeaderBytes(hdr, &call);

    uint8_t wire[DSTAR_HDR_BITS];
    dstarFec_encodeHeader(hdr, wire);

    int8_t soft[DSTAR_HDR_BITS];
    for (size_t i = 0u; i < DSTAR_HDR_BITS; i++)
        soft[i] = wire[i] ? 100 : -100;

    /* Clean roundtrip */
    uint8_t dec[DSTAR_HDR_BYTES];
    memset(dec, 0, sizeof(dec));
    REQUIRE(dstarFec_decodeHeader(soft, dec));
    REQUIRE(memcmp(dec, hdr, DSTAR_HDR_BYTES) == 0);

    /* Contiguous 20-bit burst erasure/flip on the wire: spread by 24x28
     * interleaver so Viterbi corrects every single bit cleanly */
    int8_t burst[DSTAR_HDR_BITS];
    memcpy(burst, soft, sizeof(burst));
    for (size_t i = 100u; i < 120u; i++)
        burst[i] = (int8_t)(-burst[i]);
    memset(dec, 0, sizeof(dec));
    REQUIRE(dstarFec_decodeHeader(burst, dec));
    REQUIRE(memcmp(dec, hdr, DSTAR_HDR_BYTES) == 0);

    /* Spaced hard flips + erasures across the entire 660-bit header */
    int8_t noisy[DSTAR_HDR_BITS];
    memcpy(noisy, soft, sizeof(noisy));
    for (size_t i = 7u; i < DSTAR_HDR_BITS; i += 37u)
        noisy[i] = (int8_t)(-noisy[i]);
    for (size_t i = 19u; i < DSTAR_HDR_BITS; i += 41u)
        noisy[i] = 0;
    memset(dec, 0, sizeof(dec));
    REQUIRE(dstarFec_decodeHeader(noisy, dec));
    REQUIRE(memcmp(dec, hdr, DSTAR_HDR_BYTES) == 0);

    /* Pure garbage must fail CRC */
    int8_t garbage[DSTAR_HDR_BITS];
    for (size_t i = 0u; i < DSTAR_HDR_BITS; i++)
        garbage[i] = ((i * 53u) & 1u) ? 90 : -90;
    REQUIRE_FALSE(dstarFec_decodeHeader(garbage, dec));
}

/* =========================================================================
 * Slow-Data Link Unit Tests (Text + Embedded Header Recovery)
 * ========================================================================= */

TEST_CASE("D-STAR slow-data text message and late-entry header recovery",
          "[dstar][link]")
{
    struct dstarTxCall call = makeTestCall("W1AW", "U62", "CQCQCQ",
                                           "W1AW   B", "W1AW   G",
                                           "Ultra 62 C62 Test!");
    uint8_t hdr41[DSTAR_HDR_BYTES];
    dstarTx_buildHeaderBytes(hdr41, &call);

    DstarHarness h(false);

    /* Feed 2 superframes (42 voice frames) directly into DstarLink with NO RF
     * header first — verifies late-entry header recovery (0x55/0x51) in
     * superframe 0 and 20-char text message (0x40..0x43) in superframe 1 */
    for (uint32_t seq = 0u; seq < 42u; seq++) {
        uint8_t bits96[DSTAR_DV_FRAME_BITS];
        auto voice = makeVoicePattern(seq);
        dstarTx_voiceFrameBits(bits96, voice.data(), hdr41, &call, seq);

        uint8_t frame12[DSTAR_DV_FRAME_BYTES];
        memset(frame12, 0, sizeof(frame12));
        for (size_t b = 0u; b < DSTAR_DV_FRAME_BITS; b++) {
            if (bits96[b] != 0u)
                frame12[b >> 3] |= (uint8_t)(1u << (b & 7u));
        }

        dstarLink_voiceFrame(&h.link, frame12, (seq % 21u) == 0u, h.nowMs);
        h.nowMs += 20;
    }

    REQUIRE(h.starts.size() == 1u);
    REQUIRE(h.updates.size() >= 2u);
    REQUIRE(h.voiceFrames.size() == 42u);

    const struct dstarCallInfo &last = h.updates.back();
    REQUIRE(std::string(last.my) == "W1AW");
    REQUIRE(std::string(last.my2) == "U62");
    REQUIRE(std::string(last.ur) == "CQCQCQ");
    REQUIRE(std::string(last.rpt1) == "W1AW   B");
    REQUIRE(std::string(last.rpt2) == "W1AW   G");
    REQUIRE(std::string(last.text) == "Ultra 62 C62 Test!");

    /* Stale call timeout at 1200 ms */
    dstarLink_tick(&h.link, h.nowMs + 500);
    REQUIRE(h.ends.empty());
    dstarLink_tick(&h.link, h.nowMs + DSTAR_CALL_TIMEOUT_MS);
    REQUIRE(h.ends.size() == 1u);
}

/* =========================================================================
 * Full TX -> GMSK Modulate -> RX Demod -> DstarLink -> DstarStatus Loopback
 * ========================================================================= */

TEST_CASE("D-STAR full GMSK TX->RX loopback (normal and inverted polarity)",
          "[dstar][loopback]")
{
    struct dstarTxCall call = makeTestCall("VA3XYZ", "U62", "CQCQCQ",
                                           "VA3RPT B", "VA3RPT G",
                                           "Ultra 62 C62");
    uint8_t hdr41[DSTAR_HDR_BYTES];
    dstarTx_buildHeaderBytes(hdr41, &call);

    const uint32_t kVoiceFrames = 44u; /* > 2 full 21-frame superframes */
    std::vector<uint8_t> txBits;

    uint8_t hdrBits[DSTAR_TX_HEADER_BITS];
    size_t nHdr = dstarTx_headerBits(hdrBits, &call);
    txBits.insert(txBits.end(), hdrBits, hdrBits + nHdr);

    std::vector<std::array<uint8_t, 9>> sentVoice;
    for (uint32_t seq = 0u; seq < kVoiceFrames; seq++) {
        auto v = makeVoicePattern(seq + 10u);
        sentVoice.push_back(v);
        uint8_t vBits[DSTAR_TX_VOICE_BITS];
        dstarTx_voiceFrameBits(vBits, v.data(), hdr41, &call, seq);
        txBits.insert(txBits.end(), vBits, vBits + DSTAR_TX_VOICE_BITS);
    }

    uint8_t eotBits[DSTAR_TX_EOT_BITS];
    size_t nEot = dstarTx_eotBits(eotBits);
    txBits.insert(txBits.end(), eotBits, eotBits + nEot);
    for (int i = 0; i < 16; i++)
        txBits.push_back(0u);

    for (bool invert : { false, true }) {
        float dev = invert ? -12000.0f : 12000.0f;
        /* Include gentle DC wander + light AWGN */
        auto pcm = modulateStream(txBits, dev, 800.0f, -600.0f, 350.0f,
                                  1200u, 1200u, invert ? 99u : 42u);

        DstarHarness h(true);
        h.feed(pcm);

        REQUIRE(h.headerEvents == 1u);
        REQUIRE(h.sawInverted == invert);
        REQUIRE(h.syncFrames >= 2u);
        REQUIRE(h.eotEvents == 1u);
        REQUIRE_FALSE(dstarDemod_locked(&h.demod));

        REQUIRE(h.starts.size() == 1u);
        REQUIRE(std::string(h.starts[0].my) == "VA3XYZ");
        REQUIRE(std::string(h.starts[0].my2) == "U62");
        REQUIRE(std::string(h.starts[0].ur) == "CQCQCQ");
        REQUIRE(std::string(h.starts[0].rpt1) == "VA3RPT B");
        REQUIRE(std::string(h.starts[0].rpt2) == "VA3RPT G");

        /* Slow-data text from odd superframe arrived */
        REQUIRE_FALSE(h.updates.empty());
        REQUIRE(std::string(h.updates.back().text) == "Ultra 62 C62");

        /* All 44 voice frames + 1 final EOT silence frame received intact */
        REQUIRE(h.voiceFrames.size() >= kVoiceFrames);
        for (uint32_t seq = 0u; seq < kVoiceFrames; seq++)
            REQUIRE(h.voiceFrames[seq] == sentVoice[seq]);

        /* EOT cleanly ended the call and archived it in DstarStatus recent */
        REQUIRE(h.ends.size() == 1u);
        REQUIRE_FALSE(dstarStatus_active());
        REQUIRE(dstarStatus_recentCount() == 1u);

        struct dstarStatusCall rec;
        REQUIRE(dstarStatus_recent(0u, &rec));
        REQUIRE(std::string(rec.call.my) == "VA3XYZ");
        REQUIRE(std::string(rec.call.text) == "Ultra 62 C62");

        struct dstarStatus st;
        dstarStatus_get(&st);
        REQUIRE(st.good >= kVoiceFrames + 1u);
        REQUIRE(st.bad == 0u);
        REQUIRE(st.inverted == invert);
    }
}

TEST_CASE("D-STAR late-entry Data Sync lock and slow-data header/text recovery",
          "[dstar][loopback][late-entry]")
{
    struct dstarTxCall call = makeTestCall("N0TEST", "HT ", "CQCQCQ",
                                           "N0RPT  C", "N0RPT  G",
                                           "Late Entry OK!");
    uint8_t hdr41[DSTAR_HDR_BYTES];
    dstarTx_buildHeaderBytes(hdr41, &call);

    /* Omit preamble & RF header completely: start 5 frames before superframe 0
     * (frames 16..20 of a prior superframe), then send superframes 0 and 1
     * (42 frames total) followed by EOT! */
    std::vector<uint8_t> txBits;
    for (uint32_t seq = 16u; seq < 21u; seq++) {
        uint8_t vBits[DSTAR_TX_VOICE_BITS];
        dstarTx_voiceFrameBits(vBits, dstarSilenceAmbe, hdr41, &call, seq);
        txBits.insert(txBits.end(), vBits, vBits + DSTAR_TX_VOICE_BITS);
    }
    for (uint32_t seq = 0u; seq < 42u; seq++) {
        auto v = makeVoicePattern(seq + 100u);
        uint8_t vBits[DSTAR_TX_VOICE_BITS];
        dstarTx_voiceFrameBits(vBits, v.data(), hdr41, &call, seq);
        txBits.insert(txBits.end(), vBits, vBits + DSTAR_TX_VOICE_BITS);
    }
    uint8_t eotBits[DSTAR_TX_EOT_BITS];
    size_t nEot = dstarTx_eotBits(eotBits);
    txBits.insert(txBits.end(), eotBits, eotBits + nEot);
    for (int i = 0; i < 16; i++)
        txBits.push_back(0u);

    auto pcm = modulateStream(txBits, 12000.0f, -400.0f, 400.0f, 200.0f,
                              1200u, 1200u, 77u);

    DstarHarness h(true);
    h.feed(pcm);

    REQUIRE(h.headerEvents == 0u);
    REQUIRE(h.syncFrames >= 2u);
    REQUIRE(h.eotEvents == 1u);
    REQUIRE(h.starts.size() == 1u);
    REQUIRE(h.ends.size() == 1u);
    REQUIRE(h.voiceFrames.size() >= 42u);

    /* Both callsigns (from 0x55/0x51 slow header) and text (from 0x40..0x43)
     * must be recovered despite missing the initial RF header */
    REQUIRE(std::string(h.ends[0].my) == "N0TEST");
    REQUIRE(std::string(h.ends[0].my2) == "HT");
    REQUIRE(std::string(h.ends[0].ur) == "CQCQCQ");
    REQUIRE(std::string(h.ends[0].rpt1) == "N0RPT  C");
    REQUIRE(std::string(h.ends[0].rpt2) == "N0RPT  G");
    REQUIRE(std::string(h.ends[0].text) == "Late Entry OK!");
}

TEST_CASE("D-STAR status ring buffer, dedup, hang time, skip, and clear",
          "[dstar][status]")
{
    dstarStatus_clear();
    dstarStatus_reset(145500000u);
    REQUIRE_FALSE(dstarStatus_active());
    REQUIRE(dstarStatus_recentCount() == 0u);

    /* Push 15 distinct calls -> ring caps at 12, newest first */
    for (int i = 0; i < 15; i++) {
        struct dstarCallInfo c;
        memset(&c, 0, sizeof(c));
        snprintf(c.my, sizeof(c.my), "VE3%03d", i);
        strcpy(c.ur, "CQCQCQ");
        dstarStatus_callStart(&c, 1000LL + i * 100LL);
        REQUIRE(dstarStatus_active());
        dstarStatus_callEnd(1050LL + i * 100LL, false);
    }

    REQUIRE_FALSE(dstarStatus_active());
    REQUIRE(dstarStatus_recentCount() == DSTAR_STATUS_RECENT);

    struct dstarStatusCall newest;
    REQUIRE(dstarStatus_recent(0u, &newest));
    REQUIRE(std::string(newest.call.my) == "VE3014");

    /* Hang time shows most recent call for DSTAR_STATUS_HANG_MS */
    struct dstarStatus st;
    dstarStatus_get(&st);
    REQUIRE(dstarStatus_shownCall(&st, newest.last + 500) != nullptr);
    REQUIRE(dstarStatus_shownCall(&st, newest.last + DSTAR_STATUS_HANG_MS)
            == nullptr);

    /* Skip request roundtrip */
    REQUIRE_FALSE(dstarStatus_takeSkip());
    dstarStatus_requestSkip();
    REQUIRE(dstarStatus_takeSkip());
    REQUIRE_FALSE(dstarStatus_takeSkip());

    /* Reset preserves recent calls; clear removes them */
    dstarStatus_reset(439000000u);
    REQUIRE(dstarStatus_recentCount() == DSTAR_STATUS_RECENT);
    dstarStatus_clear();
    REQUIRE(dstarStatus_recentCount() == 0u);

    /* One-shot UR override (DST-01) */
    char ur[9] = { 0 };
    dstarStatus_clearOneShotUr();
    REQUIRE_FALSE(dstarStatus_getOneShotUr(ur));
    dstarStatus_setOneShotUr("REF001CL");
    REQUIRE(dstarStatus_getOneShotUr(ur));
    REQUIRE(std::string(ur) == "REF001CL");
    dstarStatus_clearOneShotUr();
    REQUIRE_FALSE(dstarStatus_getOneShotUr(ur));

    /* Repeater callsign formatting (DST-02) & blank default MY2 (DST-03) */
    char rpt[9] = { 0 };
    dstarTx_formatRpt("w1aw b", rpt);
    REQUIRE(std::string(rpt) == "W1AW   B");
    dstarTx_formatRpt("VK5URD B", rpt);
    REQUIRE(std::string(rpt) == "VK5URD B");
    dstarTx_formatRpt("   ", rpt);
    REQUIRE(std::string(rpt) == "");

    char ext[4];
    dstarTx_ext4(nullptr, ext);
    REQUIRE(memcmp(ext, "    ", 4u) == 0);
    dstarTx_ext4("", ext);
    REQUIRE(memcmp(ext, "    ", 4u) == 0);
    dstarTx_ext4("ht", ext);
    REQUIRE(memcmp(ext, "HT  ", 4u) == 0);
}
