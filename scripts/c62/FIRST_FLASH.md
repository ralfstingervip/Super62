<!--
 - SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 -
 - SPDX-License-Identifier: GPL-3.0-or-later
-->

# Ultra 62 First-Flash Checklist

A practical walk-through to verify your Retevis C62 after flashing **Ultra 62**
for the first time.

Flash with either the **[One-Click Web Flasher](https://ralfstingervip.github.io/Ultra62/)**
(Chrome/Edge) or `cskburn` ([FLASHING.md](FLASHING.md)). For `cskburn` commands
below, replace `/dev/ttyUSB0` with your port (`/dev/cu.…` on macOS, `COMx` with
`.\cskburn.exe` on Windows).

Keys in this checklist use OpenRTX names: **Green** = Enter / Menu, **Red** =
ESC / Back, **Up / Down** = round rocker, **Side key** = lower side button
below PTT, **P1** = Torch, **P2** = Instant Replay.

## 0. Backup & Flash

- [ ] **Back up the radio's 4 MB flash first** (Web Flasher **Backup Flash** or
      `cskburn -s /dev/ttyUSB0 -C 6 -b 115200 -v --read 0x0:0x400000:backup.bin`).
- [ ] Confirm `backup.bin` is exactly `4,194,304` bytes and save a copy off
      your computer.
- [ ] Flash `dsp_firmware.bin` at `0x100000` and `ultra62-full.bin` (or
      `ultra62-novoice.bin`) at `0x000000` via the Web Flasher or `cskburn`.
- [ ] *(Optional)* Build and flash your channel list at `0x2c0000`:

      python3 Ultra62/scripts/chlist.py my_channels.h -o channels.bin
      python3 Ultra62/scripts/chlist.py --show channels.bin
      cskburn -s /dev/ttyUSB0 -C 6 -b 115200 -v --verify-all 0x2c0000 channels.bin

- [ ] *(Optional)* Watch the live serial log while testing:

      python3 Ultra62/scripts/c62_log.py -p /dev/ttyUSB0 -o first_flash.log

To return to stock firmware at any time, enter burn mode and flash `backup.bin`
at `0x000000`. Never press PTT while flashing.

## 1. Boot, Self Test & Basics

- [ ] Powers on cleanly to the Ultra 62 splash screen and startup tone, then
      reaches the main screen.
- [ ] Volume knob, keypad, and backlight work; **P1** toggles the top white
      torch LED on/off from any screen.
- [ ] **Menu > Self test**:
  - **Parts**: Radio chip (BK4819), FM chip (`1080`), PSRAM, DSP, Audio, and
    Battery all show **green** (`Ch list` shows counts or `none` if none
    flashed).
  - **Live**: RSSI (dBm), battery voltage, and microphone bar move when you
    speak.
  - **Keys**: Every key lights up green when pressed (including PTT and side
    key); hold **#** / **\*** to change pages, hold **Red** to exit.
- [ ] **Settings persistence**: change brightness (**Side key + 7 / 8**), wait
      5+ seconds, power off and back on — the brightness and mode/frequency are
      restored.
- [ ] **Mode cycle**: hold **Side key + 5** (or long-press **5**) cycles
      through `FM → M17 → T (TETRA) → D (DMR) → N (NXDN) → P (P25) → Y (YSF)`.

## 2. FM, Broadcast Radio, Replay & Band Scope

- [ ] **FM RX**: tune a local FM channel or repeater; squelch opens cleanly
      (green frequency / `Receiving S…`), signal meter moves with yellow
      squelch tick.
- [ ] **FM TX** *(licensed frequencies only)*: PTT turns the screen red, MIC
      meter moves, and a second radio receives your audio (with CTCSS/DCS if
      configured in **Settings > FM**).
- [ ] **Fast Copy**: long-press **\*** in FM while keying a nearby radio —
      frequency and CTCSS/DCS tone appear; **Green** copies to VFO.
- [ ] **Scan**: with squelch above Off, long-press **0** to scan memory
      channels or VFO band.
- [ ] **Instant Replay**: after receiving any transmission, press **P2** — the
      last transmission replays (`Replay 1/N` at the top).
- [ ] **Broadcast FM Radio**: **Menu > FM radio** tunes 87.5–108 MHz (hold
      **Up/Down** to seek).
- [ ] **Band Scope (works from any mode)**:
  - Open **Menu > Band scope**, set **Center**, **Bandwidth**, and **Step**,
    then select **Start** (works from FM, P25, YSF, DMR, TETRA, NXDN, or M17 —
    and restores your previous mode on exit). Or press **Side key + 0** in FM.
  - Bars and 16-color waterfall sweep across the span; **Up / Down** move the
    listen cursor; **\*** / **#** zoom in/out; **Green** tunes the VFO to the
    cursor.
  - At squelch `0–6` the top line shows `SQx MUTE` (silent sweep); at squelch
    `7+` a signal at the cursor opens live audio with a green `RX` indicator.

## 3. APRS (1200 baud AFSK / AX.25)

- [ ] Open **Menu > APRS**, choose a regional **Preset** (or **Custom**
      frequency), and select **Start**.
- [ ] Verify the live AF level (`AF rms% pk peak%`) shows while listening and
      does not change with the volume knob.
- [ ] On an active APRS frequency, decoded packets populate the heard list
      (callsign, age, packet type); press **Green** to inspect decoded position,
      Mic-E, message, or telemetry details.
- [ ] *(Optional PC KISS bridge)* Connect the programming cable and run:

      python3 Ultra62/scripts/c62_kiss.py --port /dev/ttyUSB0 --monitor

      or connect YAAC / Xastir / PinPoint / APRSIS32 to `localhost:8001` as a
      KISS-over-TCP TNC (TX allowed on 144–148 MHz and 420–450 MHz with CSMA).

## 4. P25 Phase 1 (`P` mode)

- [ ] Switch to **P** mode (**Side key + 5**).
- [ ] **Conventional RX**: tune a P25 Phase 1 frequency — verify NAC, Talkgroup
      (`TG`), Radio ID (`ID`), and clear IMBE voice (`ultra62-full.bin`).
      Encrypted calls show as encrypted and stay muted.
- [ ] **Trunked RX**: tune a P25 control channel (or `P25_SITE` memory channel)
      — verify CC lock, CC quality `%`, automatic voice-grant follow to the
      voice channel, and return to CC after the call ends.
- [ ] **P25 keys**: **\*** locks NAC, **#** holds active Talkgroup, **Red**
      skips current call, **0** opens recent calls.
- [ ] **P25 Conventional TX** *(in `ultra62-full.bin` / `C62_P25_TX=ON`,
      licensed frequencies only)*: configure TX NAC, Talkgroup, Radio ID, and
      Power in **Settings > P25** and key PTT on a conventional VFO/channel
      (trunked sites stay RX-only).

## 5. Yaesu System Fusion / YSF (`Y` mode)

- [ ] Switch to **Y** mode (**Side key + 5**).
- [ ] **YSF RX**: tune a YSF repeater or hotspot — verify DN (AMBE+2) and/or VW
      (IMBE) decode, source/destination callsigns, and DG-ID display.
- [ ] **YSF keys**: **\*** locks/unlocks DG-ID filter, **Red** skips current
      call, **0** opens recent calls.
- [ ] **YSF DN TX** *(in `ultra62-full.bin` / `C62_YSF_TX=ON`, licensed
      frequencies only)*: configure TX DG-ID, Callsign, Radio ID, and Power in
      **Settings > YSF** and key PTT.

## 6. DMR (`D` mode), TETRA (`T` mode) & NXDN48 (`N` mode)

- [ ] **DMR (`D`)**: tune a DMR repeater output or hotspot — verify colour code,
      timeslot, talkgroup/radio ID, and voice (`ultra62-full.bin`). **#**
      cycles timeslot filter, **\*** locks colour code, **0** opens call
      history. For simplex DMO TX (`ultra62-full.bin` / `C62_DMR_TX=ON`), set
      Radio ID, Talkgroup, TX colour code, and Power in **Settings > DMR**.
- [ ] **TETRA (`T`)**: tune a TETRA downlink carrier — verify cell lock,
      OpenACELP clear speech, **Menu > Field test**, **# / \*** talkgroup
      filter / hold, and **0** calls list (plus call following & cell tracking
      in **Settings > TETRA**).
- [ ] **NXDN48 (`N`)**: tune a conventional or NEXEDGE Type-C trunked channel —
      verify RAN, talkgroup/unit ID, call following, and voice
      (`ultra62-full.bin`).

## If Something Goes Wrong

- **Red item in Self test:** note the exact value (`Radio chip no answer`,
  `FM chip ID`, `DSP error`, `PSRAM bad`).
- **`Channel list: none flashed` or `damaged`:** rebuild `channels.bin` with
  this repo's `scripts/chlist.py` and flash at `0x2c0000`.
- **No voice on DMR / P25 / YSF / NXDN:** make sure you flashed
  `ultra62-full.bin` (or built with `C62_DMR_VOICE=ON`, `C62_P25_VOICE=ON`,
  `C62_YSF_VOICE=ON`). `ultra62-novoice.bin` omits AMBE+2/IMBE voice codecs by
  design.
- **Need help:** capture a serial log with `scripts/c62_log.py` and open an
  issue at [github.com/ralfstingervip/Ultra62/issues](https://github.com/ralfstingervip/Ultra62/issues).
