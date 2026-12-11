/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_DSTAR_H
#define OPMODE_DSTAR_H

#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "rtx/OpMode.hpp"

/**
 * D-STAR DV operating mode: demodulates the radio's flat FM discriminator
 * output (4800 baud GMSK), decodes headers, AMBE 3600x2400 voice frames, and
 * slow-data text/headers (DstarDemod.h, DstarLink.h), plays AMBE speech
 * (DstarSpeech.h), and optionally transmits D-STAR DV (CONFIG_DSTAR_TX).
 */
class OpMode_DSTAR : public OpMode
{
public:
    OpMode_DSTAR();
    ~OpMode_DSTAR();

    virtual void enable() override;
    virtual void disable() override;
    virtual void update(rtxStatus_t *const status, const bool newCfg) override;

    virtual opmode getID() override
    {
        return OPMODE_DSTAR;
    }

    virtual bool rxSquelchOpen() override
    {
        return false;
    }

private:
    void reset();
    void pollControls(long long now);
    bool startSampling();
    void stopSampling();

    bool enabled;
    bool startRx;
    unsigned dataErrors; // Consecutive failed reads of the sample stream
    size_t settle;       // Samples still to drop after start or retune
    uint32_t freq;       // Frequency currently tuned, Hz
    pathId basebandPath;
    streamId basebandId;
};

#endif /* OPMODE_DSTAR_H */
