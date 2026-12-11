/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_APRS_H
#define OPMODE_APRS_H

#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "OpMode.hpp"

/**
 * APRS mode (core/aprs.h): decodes AFSK 1200 AX.25 frames from the radio's
 * FM (de-emphasized) receive audio, whatever the squelch, and hands them to
 * aprs_rxFrame(). Nothing goes to the speaker.
 *
 * Transmits the frames of aprs_txNext() (CSMA first), as AFSK through
 * SOURCE_MCU -> SINK_RTX at AFSK_SAMPLE_RATE.
 *
 * Needs a 48 kHz RX audio input and a radio driver that receives
 * OPMODE_APRS as FM.
 */
class OpMode_APRS : public OpMode
{
public:
    OpMode_APRS();
    ~OpMode_APRS();

    virtual void enable() override;
    virtual void disable() override;
    virtual void update(rtxStatus_t *const status, const bool newCfg) override;

    virtual opmode getID() override
    {
        return OPMODE_APRS;
    }

    virtual bool rxSquelchOpen() override
    {
        return false;
    }

private:
    void startSampling();
    void stopSampling();
    bool startTx(rtxStatus_t *const status);
    void endTx(bool done);

    bool startRx;
    bool txPending; /* A frame is in the modulator, waiting for the channel */
    uint32_t session; /* aprs_session() when enabled / last synced */
    pathId rxPath;
    streamId rxStream;
    pathId txPath;
    streamId txStream;
    long long nextSlot; /* getTick() of the next CSMA check */
    long long queuedAt;
    long long txStart;
};

#endif /* OPMODE_APRS_H */
