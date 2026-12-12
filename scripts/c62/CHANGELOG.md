<!--
 - SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 -
 - SPDX-License-Identifier: GPL-3.0-or-later
-->

# Ultra 62 Changelog

All notable releases of **Ultra 62** firmware and Web Tools for the Retevis C62.

---

## v2.1.0 (2026-12-12)

- **DSP changed?** No (`dsp_firmware.bin` unchanged — skip DSP when updating from v1.0.0–v2.0.1; the Web Flasher now skips identical regions automatically via MD5).
- **Channel-list format changed?** Backward-compatible extension (existing `OCHL` v2 / `DMRC` v2 / `P25X` v1 images continue to load unchanged; new optional fields add per-channel DMR TG/CC/TS/Private, DMR contact flags, NXDN split/RAN/TG/LCN, P25/YSF/D-STAR TX splits, YSF TX DG-ID, and P25_TG `SYS(sysId)`).

### Firmware Highlights
- **FM & General:** Transmit Timeout Timer (**TOT**: 60/120/180 s/Off), FM Busy Channel Lockout (**BCL**: Off/Carrier/Diff tone), **Monitor** & **Reverse** repeater-input check, quick **Mode Picker**, programmable **P1/P2** short/long keys, Digital RX boost & TX mic gain, Key beep & startup sound mute, crash diagnostics reported over PC Link (`crash=`), and `Side key + 0` Band Scope launch from any mode.
- **APRS:** On-radio **Position** beacon (`lat`/`lon`, symbol & path presets, custom comment), on-radio **Message Inbox** & reply, `APZ062` tocall, plus `c62_kiss.py` auto-start (`@A 1`, `--no-autostart`).
- **DMR:** Per-channel TX TG/CC/TS/Private in channel lists, DMR contact flags (`DMR_PRIVATE`, `DMR_BLOCK`, `DMR_PRIO`), Talker Alias decode, on-radio TG filter/lockout, and TX admit control.
- **P25 Phase 1:** Per-channel TX split frequency & effective TX NAC, multi-system `P25_TG(..., SYS(sysId))`, 16-entry RAM talkgroup lockouts, Monitor-All toggle, trunking hang time / emergency bypass / unit-to-unit tuning, patch supergroup/member matching, and unfollowed grant miss diagnostics.
- **YSF, D-STAR & NXDN:** Repeater TX split frequencies for YSF/D-STAR/NXDN, per-channel YSF TX DG-ID, D-STAR reflector quick-link (`REF`/`XRF`/`DCS`), and per-channel NXDN RAN/TG/LCN + TX admit control.
- **TETRA:** On-radio talkgroup Ignore/Save, `Red` (ESC) skips active call, and expanded Field Test screen.

### Web Suite & Tooling Highlights
- **Flash Radio (`#flash`):** Manifest version/date badge + Changelog link, automatic pre-write MD5 skip (saves ~40 s on DSP), one-time backup guard + **Quick Calibration Backup (64 KB)**, **Back Up / Restore Settings & M1–M200 (64 KB)** (`0x2B0000`), calibration mismatch protection on 4 MB restore, USB VID port filtering + *Show all ports* toggle, and USB cable driver links.
- **Channel Editor (`#channels`):** Auto-save to `localStorage` + 1-level **Undo** + confirmation prompts, **Read from Radio** (`0x2C0000`) & 4 MB backup slicing, RFC-4180 **CHIRP CSV & RadioID/OpenGD77 CSV import** + **Export CHIRP CSV**, row reorder/duplicate/sort controls, TX toggles & per-channel digital fields for P25/YSF/DMR/NXDN/D-STAR, and non-blocking amber warnings.
- **Live Monitor (`#monitor`):** Collapsible **Radio Settings** panel (`@s`), firmware version & update-available banner, 5 s connection watchdog, **Side** latch & touch long-press (`>= 600 ms`), **Save PNG** (4× nearest-neighbor), **Record WAV** (8 kHz 16-bit mono PCM), incremental sticky-scroll feed, ISO timestamps, CSV log export, and clickable `aprs.fi` callsign links.
- **Docs:** Restored full **[TETRA.md](TETRA.md)** manual, added `scripts/requirements.txt`, and added **Legal & Responsible Use** guidance.

---

## v2.0.1 (2026-12-11)

- **DSP changed?** No (`dsp_firmware.bin` unchanged).
- **Channel-list format changed?** No.

### Highlights
- Hardware-verified audit hardening across all digital voice codecs, FEC decoders, OpModes, audio codec, NVM, and PCLink.
- SRAM/PSRAM optimization and stability fixes for `ultra62-full.bin` and `ultra62-novoice.bin`.
- Hardened Web Serial flasher, Channel Editor, and Live Monitor in `docs/`.

---

## v2.0.0 (2026-12-11)

- **DSP changed?** No (`dsp_firmware.bin` unchanged from v1.0.0).
- **Channel-list format changed?** Yes (added `DSTAR_CHANNEL` / `OPMODE_DSTAR` and TX flags for `P25_CHANNEL`/`YSF_CHANNEL`).

### Highlights
- **D-STAR DV RX & TX (`S` mode)** with AMBE 3600×2400 voice (`ultra62-full.bin`), late-entry Data Sync, and slow-data header/20-char text recovery.
- **NXDN48 conventional TX** enabled in `ultra62-full.bin`.
- **Standalone on-radio APRS beacons** & canned messages (`#` immediate beacon, auto-beacon timer).
- **On-Radio Channel Editor (`M1–M200`)**, **Dual-Watch / Priority Channel**, and **Custom Range Scanner** with live CTCSS/DCS readout.
- **3-Tab Browser Suite:** added visual **Channel Editor (`#channels`)** and **Live Monitor (`#monitor`)** alongside **Flash Radio (`#flash`)**.
- PSRAM reclamation (15 s Instant Replay + 64 KB TETRA log ring) so all 8 modes + voice + TX fit comfortably together.

---

## v1.0.0 (2026-12-11)

- **DSP changed?** Yes (initial `dsp_firmware.bin` required at `0x100000`).
- **Channel-list format changed?** Initial Ultra 62 `OCHL` v2 + `DMRC` v2 + `P25X` v1 format.

### Highlights
- Initial **Ultra 62** release forked from Super62 / OpenRTX.
- Added **P25 Phase 1** (conventional + trunked control-channel following + conventional TX), **Yaesu System Fusion (YSF)** DN/VW RX & DN TX, **APRS** 1200-baud AFSK/AX.25 RX/TX + KISS-over-TCP bridge (`c62_kiss.py`), **DMR** simplex DMO TX, **Band Scope** waterfall, and the zero-install Web Serial **Flash Radio** tool.
