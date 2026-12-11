<!--
 - SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 -
 - SPDX-License-Identifier: GPL-3.0-or-later
-->

<!--
 - Made by scripts/c62/sync_readme.py from scripts/c62/README.md: edit that
 - file, then run the script.
-->

> **Ultra 62** — multi-mode firmware for the Retevis C62, forked from
> [Super62](https://github.com/jkzh0u/Super62) / [OpenRTX](https://github.com/OpenRTX/OpenRTX).
> **[One-Click Web Flasher](https://ralfstingervip.github.io/Ultra62/)** ·
> **[GitHub Repo](https://github.com/ralfstingervip/Ultra62)** ·
> OpenRTX README: [README.md](../README.md) · Source: [scripts/c62/README.md](../scripts/c62/README.md)

# Ultra 62 — Multi-Mode Firmware for the Retevis C62

**Ultra 62** turns the affordable Retevis C62 handheld into a multi-mode digital
and analog transceiver/scanner — forked from
[Super62](https://github.com/jkzh0u/Super62) and
[OpenRTX](https://github.com/OpenRTX/OpenRTX), and hardware-verified on the
Retevis C62.

> ### ⚡ [One-Click Web Flasher — Flash Directly from Chrome or Edge](https://ralfstingervip.github.io/Ultra62/)
> No software to install: back up your stock flash, flash **Ultra 62** (`ultra62-full.bin` or `ultra62-novoice.bin`), and upload custom channel lists straight from your browser at **[ralfstingervip.github.io/Ultra62](https://ralfstingervip.github.io/Ultra62/)**.
>
> **[Releases](https://github.com/ralfstingervip/Ultra62/releases)** · **[Flashing Guide](../scripts/c62/FLASHING.md)** · **[First-Flash Checklist](../scripts/c62/FIRST_FLASH.md)** · **[Source Repo](https://github.com/ralfstingervip/Ultra62)**

---

## Features at a Glance

### Modes Supported (`Side key + 5` to cycle)

- **FM** — Analog RX/TX with CTCSS/DCS tones, repeater shifts, 12.5 / 25 kHz
  bandwidth, **Fast Copy** (long `*`), band & memory **Scan** (long `0`), VOX,
  DTMF / 1750 Hz tone burst, Talk Permit & Roger beeps, 200 on-radio FM memory
  slots, and a signal meter with squelch marker.
- **Band Scope** (`Menu > Band scope` or `Side key + 0`) — Works from **any
  mode** (auto-switches to FM and restores your previous mode cleanly on exit):
  80-bar live spectrum + 16-color waterfall, locked center with movable listen
  cursor (`Up` / `Down`), zoom (`*` / `#`), `Enter` to tune VFO to the cursor,
  and squelch-gated cursor audio (`SQ0–6 MUTE`, `SQ7+` live audio).
- **APRS** (`Menu > APRS`) — Built-in 1200 baud AFSK / AX.25 **RX & TX**:
  worldwide regional frequency presets + custom frequency entry, on-radio heard
  list + packet detail screen (position, Mic-E, messages, telemetry), live AF
  level indicator, plus a PC-link **KISS-over-TCP** bridge
  (`scripts/c62_kiss.py`, port `8001`) with CSMA and band-safe TX calibrated to
  ±3.0 kHz.
- **P25 Phase 1** (`P` mode) — Conventional & **trunked** RX (control-channel
  auto-follow, multi-CC hunting, CC quality `%`, NAC lock `*`, TG hold `#`,
  skip `ESC`, recent calls `0`, encrypted call detection & mute), IMBE
  7200x4400 voice decode, and **conventional P25 TX** (NAC, Talkgroup, Radio ID,
  Power in `Settings > P25`).
- **Yaesu System Fusion / YSF** (`Y` mode) — C4FM RX for **DN** (AMBE+2) &
  **VW** (IMBE) with DG-ID filter/lock (`*`), callsign display, recent calls
  (`0`), and **YSF DN TX** (DG-ID, Callsign, Radio ID, Power in
  `Settings > YSF`).
- **DMR** (`D` mode) — RX & **simplex DMO TX** (Pi-Star / MMDVM compatible)
  with AMBE+2 voice, timeslot filter (`#`), colour code lock (`*`), callsign /
  talkgroup aliases, and Radio ID / Talkgroup / TX Colour Code / Power in
  `Settings > DMR`.
- **TETRA** (`T` mode) — TMO downlink & DMO RX with OpenACELP clear speech,
  multi-carrier call following, automatic cell roaming, flash-saved calls,
  talkgroup filters/holds/priorities/alarms, SDS messages, activity stats, and
  Field Test screen.
- **NXDN48** (`N` mode) — Conventional & NEXEDGE Type-C trunked RX with RAN
  filter and talkgroup aliases (plus optional TX build flag).
- **M17** — Open-source digital voice RX/TX (Codec2 3200).

### Everyday Extras

- **Broadcast FM Radio** (`Menu > FM radio`) — 87.5–108 MHz on the built-in
  BK1080 chip with seek & 9 station presets (mutes automatically when your FM
  channel receives).
- **Instant Replay (`P2`)** — Replays the last 30 s of received audio in any
  mode, plus on-radio call history (`0`).
- **Torch (`P1`)** — Top white LED on/off anytime, even with the screen asleep.
- **Web Flasher & Browser Console** — Flash or back up directly from Chrome /
  Edge at **[ralfstingervip.github.io/Ultra62](https://ralfstingervip.github.io/Ultra62/)**,
  or connect over the programming cable for live audio, screen mirror, call
  log, settings, and remote control.
- **Settings Persistence & Custom Channel Lists** — Settings and active
  frequency/mode auto-save after 5 s; build your own multi-mode channel list
  with `scripts/chlist.py` (FM, TETRA, DMR, NXDN, P25 conventional/trunked
  sites, and YSF).

> **Licensing note:** Transmitting requires an appropriate amateur or
> commercial licence for the band and frequency you use. TETRA (`T`) and
> trunked P25 sites are receive-only.

---

## Quick Start

### 1. One-Click Web Flasher (Easiest — No Install)

1. Plug a 2-pin Kenwood USB programming cable into your computer.
2. Open **[ralfstingervip.github.io/Ultra62](https://ralfstingervip.github.io/Ultra62/)**
   in **Chrome** or **Edge**.
3. Put the C62 into **burn mode**: radio **off**, plug the cable firmly in,
   **hold the lower side key** (below PTT), turn the radio **on**, hold 1 s,
   then release. The screen stays **dark**. *(Never press PTT while flashing.)*
4. Click **Connect** → **Backup Flash** first and save your 4 MB `backup.bin`
   somewhere safe (it holds per-unit calibration and is the only way back to
   stock firmware).
5. Re-enter burn mode, select **Ultra 62 Full** (`ultra62-full.bin`) or
   **No-Voice** (`ultra62-novoice.bin`) — plus `dsp_firmware.bin` on your first
   flash — and click **Flash**.
6. Reboot normally and check **Menu > Self test** ([FIRST_FLASH.md](../scripts/c62/FIRST_FLASH.md)).

### 2. Command-Line Alternative (`cskburn`)

Prefer the terminal or flashing a local Docker build? See
**[FLASHING.md](../scripts/c62/FLASHING.md)** for macOS, Linux, and Windows steps. In brief
(re-enter burn mode before each command):

```bash
# 1. Back up your radio's 4 MB flash first (once, per unit)
cskburn -s /dev/ttyUSB0 -C 6 -b 115200 -v --read 0x0:0x400000:backup.bin

# 2. Flash DSP firmware (first time) + Ultra 62 firmware
cskburn -s /dev/ttyUSB0 -C 6 -b 115200 -v --verify-all \
    0x100000 dsp_firmware.bin \
    0x000000 ultra62-full.bin

# 3. Optional: flash your custom channel list
cskburn -s /dev/ttyUSB0 -C 6 -b 115200 -v --verify-all 0x2c0000 channels.bin
```

---

## Button Quick Reference

| On the radio | Name here |
|---|---|
| Green key (top left) | **Enter** / **Green** (opens Menu) |
| Red key (top right) | **ESC** / **Red** (back, cancel, VFO/Memory) |
| Round rocker between them | **Up** / **Down** |
| **P1** / **P2** | Torch / Instant Replay |
| Side button below PTT | **Side key** (shortcut modifier) |

### Main Screen (Any Mode)

| Button | Action |
|---|---|
| **Green** (Enter) | Open **Menu** (`Channels`, `Band scope`, `APRS`, `FM radio`, `Saved calls`, `Field test`, `Self test`, `Settings`, …) |
| **Red** (ESC) | Switch VFO / Memory mode (FM; long **Red** in T mode) · Skip active call in P25 / YSF / NXDN |
| **Up** / **Down** | VFO: step frequency · Memory: previous / next channel in the same mode |
| **1–9** | VFO: direct frequency entry (7 digits, or **Enter** early) · Memory: type channel number |
| Long **1–9** | Same as **Side key + number** without holding the side key (long **9** also unlocks keypad) |
| **0** | Call history / recent calls (`FM`, `M17`, `D`, `P`, `Y`) · Calls list (`T`) |
| Long **0** | FM: scan memory channels or VFO band · T: best-signal cell search |
| Long **\*** | FM: **Fast Copy** frequency + CTCSS/DCS from a nearby radio |
| **P1** | **Torch** LED on / off (any screen, even asleep) |
| **P2** | **Instant Replay** last transmission (press again for older; hold to stop) |

### Shortcuts (`Side key + number`)

Hold **Side key** and press a number (or long-press **Side key** alone to latch
shortcut mode; press again to unlatch):

| Side key + | Action |
|---|---|
| **5** | Cycle mode: **FM → M17 → T (TETRA) → D (DMR) → N (NXDN) → P (P25) → Y (YSF)** |
| **1 / 2 / 3** | FM: CTCSS mode / tone down / tone up |
| **4** | FM: bandwidth 12.5 / 25 kHz |
| **6** | Transmit power (1 / 2.5 / 5 W) |
| **7 / 8** | Display brightness down / up |
| **9** | Lock / unlock keypad |
| **0** | FM: open **Band Scope** · Other modes: dump stored serial receive log |

### Digital Mode Keys

| Mode | `#` | `*` | `Red` (ESC) | `0` |
|---|---|---|---|---|
| **P25 (`P`)** | Hold / release active Talkgroup | Lock / unlock active NAC | Skip current call | Recent calls |
| **YSF (`Y`)** | — | Lock / unlock active DG-ID | Skip current call | Recent calls |
| **DMR (`D`)** | Timeslot filter (Both / TS1 / TS2) | Lock / unlock Colour Code | — | Call history |
| **TETRA (`T`)** | Short: next TG filter · Long: hold TG | Short: prev TG filter · Long: toggle signal figures | Best-signal search (long: VFO/Mem) | Short: calls list · Long: cell search |
| **NXDN (`N`)** | — | — | Skip current call | — |

---

## Mode & Feature Guides

### Band Scope (`Menu > Band scope` or `Side key + 0`)

- Works from **any operating mode** — starting it from P25, YSF, DMR, TETRA,
  NXDN, or M17 automatically switches to FM for the sweep and restores your
  previous mode cleanly on exit.
- Set **Center**, **Bandwidth** (`200 kHz` to `20 MHz`), and **Step** (`1` to
  `100 kHz`), then choose **Start**.
- **Keys in scope:** `Up` / `Down` move the yellow listen cursor; `*` / `#`
  zoom in/out; **Green** tunes the VFO to the cursor; **Red** exits.
- **Cursor audio:** Because the C62 noise floor sits around `-101` to `-104 dBm`,
  squelch levels `0–6` show `SQx MUTE` (continuous silent sweep), while squelch
  `7+` (`-97 dBm` and up) unmutes live audio at the cursor with a green `RX`
  badge.

### APRS (`Menu > APRS` & `scripts/c62_kiss.py`)

- Built-in 1200 baud Bell 202 AFSK / AX.25 modem (48 kHz software demodulator +
  flat-path TX calibrated to `±3.0 kHz` peak deviation).
- Choose a regional **Preset** (Australia `145.175`, N. America `144.390`,
  Europe `144.800`, New Zealand `144.575`, China `144.640`, Japan `144.660`,
  Brazil `145.570`, Argentina `144.930`, Philippines `144.740`, ISS `145.825`,
  UHF R1 `432.500`) or enter any **Custom** frequency, then select **Start**.
- **On-radio UI:** Live heard list (callsign, age, packet type) + live AF level
  (`AF rms% pk peak%`); press **Green** on any station to inspect decoded
  position, Mic-E, message, or telemetry details.
- **PC KISS-over-TCP Bridge:** Connect YAAC, Xastir, APRSIS32, or PinPoint over
  the programming cable:

  ```bash
  pip install pyserial
  python3 Ultra62/scripts/c62_kiss.py --port /dev/ttyUSB0            # KISS-TCP on localhost:8001
  python3 Ultra62/scripts/c62_kiss.py --port /dev/ttyUSB0 --monitor  # live TNC2 monitor
  ```

  TX uses CSMA (squelch-gated, 100 ms slots) and is restricted to amateur VHF/UHF
  bands (`144–148 MHz` and `420–450 MHz`).

### P25 Phase 1 (`P` mode)

- **Conventional & Trunked RX:** Full TIA-102.BAAA/BABA/AABB stack with
  4800 baud C4FM demodulator, BCH/Golay/RS/Viterbi FEC, IMBE 7200x4400 voice
  decoding (`ultra62-full.bin`), and automatic encryption detection & mute.
- **Trunked control-channel following:** Tune any P25 Phase 1 control channel
  (or a `P25_SITE` channel list entry with multiple CCs). Displays WACN / SYS /
  RFSS / SITE and rolling CC quality `%`, automatically follows clear voice
  grants to traffic channels, skips encrypted grants without ping-ponging,
  returns cleanly on TDU/hangtime, and hunts alternate CCs if the primary CC
  fades.
- **Conventional P25 TX** (`ultra62-full.bin` / `-DC62_P25_TX=ON`): Configure
  **TX NAC** (hex, default `293`), **Talkgroup**, **Radio ID**, and **Power**
  in **Menu > Settings > P25**. Trunked sites remain RX-only for safety.

### Yaesu System Fusion / YSF (`Y` mode)

- **C4FM RX:** Decodes both **DN** (`DT=2`, AMBE+2) and **VW** (`DT=3`, IMBE
  7200x4400) frames, displays source/destination callsigns and DG-ID, filters by
  DG-ID (`*` or **Settings > YSF**), and logs recent calls (`0`).
- **YSF DN TX** (`ultra62-full.bin` / `-DC62_YSF_TX=ON`): Configure **TX DG-ID**
  (`00–99`), **Callsign**, **Radio ID**, and **Power** in **Menu > Settings >
  YSF** for simplex or Pi-Star / MMDVM hotspot operation.

### DMR (`D` mode)

- Receives DMR repeaters and simplex stations with talkgroup/unit aliases
  (`DMR_ID`), timeslot filter (`#`), colour code lock (`*`), call history (`0`),
  and AMBE+2 voice (`ultra62-full.bin`).
- **Simplex DMO TX** (`ultra62-full.bin` / `-DC62_DMR_TX=ON`): Pi-Star / MMDVM
  compatible direct-mode TX. Configure **Radio ID**, **Talkgroup**, **TX colour
  code**, and **Power** in **Menu > Settings > DMR** (PTT works on VFO or
  `DMR_CHANNEL` entries without `RX_ONLY`).

### TETRA (`T` mode) & NXDN48 (`N` mode)

- **TETRA (`T`):** Receives TMO downlinks and DMO bursts with **OpenACELP**
  clear speech (patent-free, included in all builds), multi-carrier call
  following, automatic cell roaming across sites/tunnels, talkgroup filters &
  priorities, flash-saved calls (`Menu > Saved calls`), SDS `Menu > Messages`,
  `Menu > Activity`, **Menu > Field test**, and a 256 kB PSRAM receive log
  (`scripts/c62_log.py` / `Side key + 0`).
- **NXDN48 (`N`):** Receives conventional and NEXEDGE Type-C trunked networks
  with RAN filtering, talkgroup aliases (`NXDN_ID`), and optional TX
  (`-DC62_NXDN_TX=ON`).

### Browser Console, Self Test & Serial Log

- **Self Test (`Menu > Self test`):** Read-only diagnostics for BK4819 radio
  chip, BK1080 FM chip, PSRAM, DSP, Audio, Battery, Channel List, Live RSSI /
  Mic, Keypad matrix, and live BK4819 registers.
- **Serial Log:** Watch live TETRA / DMR / P25 / YSF / NXDN / APRS telemetry at
  115200 baud:

  ```bash
  python3 Ultra62/scripts/c62_log.py -p /dev/ttyUSB0 -o radio.log
  ```

- **PC Link / Browser Console:** Live 8 kHz ADPCM speaker audio, screen mirror,
  call status, and remote control travel over the same cable alongside the log
  (`C62_PCLINK=ON`).

---

## Prebuilt Firmware

Ready-to-flash binaries are hosted on the
**[Web Flasher](https://ralfstingervip.github.io/Ultra62/)** and
**[GitHub Releases](https://github.com/ralfstingervip/Ultra62/releases)**:

| Image | Voice Codecs & Digital TX | Best For |
|---|---|---|
| **`ultra62-full.bin`** | **Full Voice + TX:** OpenACELP (TETRA), Codec2 (M17), plus `mbelib-neo` AMBE+2 & IMBE RX/TX for **P25, YSF, DMR & NXDN** | Full multi-mode experience (P25 conv/trunked voice + TX, YSF DN/VW + TX, DMR RX/TX, TETRA, NXDN, APRS, Band Scope, FM) |
| **`ultra62-novoice.bin`** | **Patent-Free / No-Voice:** FM, Band Scope, APRS, M17, TETRA clear speech (OpenACELP), plus metadata/trunking decode for P25, YSF, DMR & NXDN (omits AMBE+2 / IMBE) | Regions or uses requiring patent-free builds without AMBE+2 / IMBE |
| **`dsp_firmware.bin`** | Required CSK6 DSP image (flash once at `0x100000`) | First-time installation |

Every push to GitHub also runs the **Build Ultra 62** GitHub Actions workflow
(producing `ultra62.bin` + `dsp_firmware.bin` with default patent-free CMake
options).

---

## Custom Channel Lists

Channel lists live in their own flash partition (`0x2c0000`, up to 64 kB) so
you can update channels and talkgroup aliases without reflashing the firmware.
Start from [`channels/example.h`](../scripts/c62/channels/example.h) (or
[`channels/ttc_tetra.h`](../scripts/c62/channels/ttc_tetra.h) for a full TETRA example):

```c
// FM (name, rx_hz, tx_hz [0 = RX only], bw_hz [12500/25000], rx_tone, tx_tone)
FM_CHANNEL("2m Calling", 146520000, 146520000, 25000, 0, 0)
FM_CHANNEL("70cm Rptr",  443150000, 448150000, 12500, 1035, 1035)

// P25 Phase 1 conventional & trunked site + aliases
P25_CHANNEL("P25 Conv",  439125000, 0x293)
P25_SITE("Metro P25",    439125000, 439137500)
P25_TG(1024, "Dispatch", P25_ALLOW | P25_PRIORITY(5))
P25_RID(123456, "Unit 1")

// Yaesu System Fusion (name, freq_hz [, dg_id 0..99])
YSF_CHANNEL("YSF Local", 439125000, 0)

// DMR simplex / repeater & contacts
DMR_CHANNEL("DMR Simp",  446100000, "")
DMR_CHANNEL("DMR Rptr",  443850000, "", RX_ONLY)
DMR_ID(3020, "Regional")

// TETRA carriers, filters & talkgroups
CPS_CHANNEL("TETRA 1",   390012500, OPMODE_TETRA)
TETRA_FILTER(OPS, "Operations")
TETRA_ID(1001, "Dispatch", TF(OPS) | TF_PRIORITY(5))

// NXDN48
NXDN_CHANNEL("NXDN Ch1", 160830000)
NXDN_ID(100, "Dispatch")
```

Compile and inspect with Python 3 (no extra packages needed):

```bash
python3 Ultra62/scripts/chlist.py my_channels.h -o channels.bin
python3 Ultra62/scripts/chlist.py --show channels.bin
```

Then flash `channels.bin` at `0x2c0000` via the
[Web Flasher](https://ralfstingervip.github.io/Ultra62/) or `cskburn`.

---

## Build with Docker

You only need Docker and git (on Windows, run inside WSL2). The container
bundles Zephyr SDK 0.16.8, `west`, CMake, Ninja, and Meson.

```bash
mkdir c62-ws && cd c62-ws
git clone https://github.com/ralfstingervip/Ultra62.git

# Build the toolchain image once (~2 GB)
docker build -t openrtx-c62 Ultra62/scripts/c62

# Default patent-free build (downloads ListenAI Zephyr fork on first run)
docker run --rm -it --user "$(id -u):$(id -g)" \
    -v "$PWD":/work openrtx-c62

# Full Voice + Digital TX build (DMR + P25 + YSF voice & TX)
docker run --rm -it --user "$(id -u):$(id -g)" \
    -v "$PWD":/work openrtx-c62 c62-build \
    -DC62_DMR_VOICE=ON -DC62_DMR_TX=ON \
    -DC62_P25_VOICE=ON -DC62_P25_TX=ON \
    -DC62_YSF_VOICE=ON -DC62_YSF_TX=ON
```

Outputs are written to `Ultra62/build_c62/zephyr/`:

| File | Flash at |
|---|---|
| `Ultra62/build_c62/zephyr/zephyr.bin` | `0x000000` |
| `Ultra62/build_c62/zephyr/dsp_firmware.bin` | `0x100000` |
| `Ultra62/build_c62/zephyr/channels.bin` *(when `-DC62_CHANNELS=` is set)* | `0x2c0000` |

### CMake Build Options

CMake caches options in `build_c62`. Pass an option again to change it, or
delete `Ultra62/build_c62` for a clean build.

| Option | Default | Effect |
|---|---|---|
| `C62_P25` | `ON` | P25 Phase 1 receive mode (`P`) |
| `C62_P25_TRUNK` | `ON` | P25 Phase 1 trunked control-channel following & multi-CC hunting |
| `C62_P25_VOICE` | `OFF` | P25 IMBE 7200x4400 voice decode/encode (`mbelib-neo`) |
| `C62_P25_TX` | `OFF` | P25 Phase 1 conventional transmit (add `C62_P25_VOICE=ON` for voice) |
| `C62_YSF` | `ON` | Yaesu System Fusion receive mode (`Y`) |
| `C62_YSF_VOICE` | `OFF` | YSF AMBE+2 (DN) & IMBE (VW) voice decode/encode (`mbelib-neo`) |
| `C62_YSF_TX` | `OFF` | YSF DN transmit (add `C62_YSF_VOICE=ON` for voice) |
| `C62_DMR` | `ON` | DMR receive mode (`D`) |
| `C62_DMR_VOICE` | `OFF` | DMR & NXDN AMBE+2 voice decode/encode (`mbelib-neo`) |
| `C62_DMR_TX` | `OFF` | DMR simplex DMO transmit (add `C62_DMR_VOICE=ON` for voice) |
| `C62_DMR_TX_SRC` | `37271` | Default DMR TX Radio ID until set in `Settings > DMR` |
| `C62_DMR_TX_TG` | `37270` | Default DMR TX Talkgroup until set in `Settings > DMR` |
| `C62_NXDN` | `ON` | NXDN48 conventional & NEXEDGE Type-C trunked receive mode (`N`; needs `C62_DMR`) |
| `C62_NXDN_TX` | `OFF` | NXDN48 conventional transmit (needs `C62_NXDN` & `C62_DMR_TX`) |
| `C62_TETRA` | `ON` | TETRA TMO downlink & DMO receive mode (`T`, `libtetra`) |
| `C62_TETRA_SPEECH` | `ON` | Clear TETRA speech (`OpenACELP`) and flash-saved calls |
| `C62_TETRA_FOLLOW` | `ON` | Follow TETRA calls across cell traffic carriers |
| `C62_TETRA_ROAM` | `ON` | Automatic TETRA cell tracking & roaming |
| `C62_TETRA_LOG` | `ON` | Serial receive log (115200 baud) + PSRAM log ring (`Side key + 0`) |
| `C62_TETRA_LOG_HISTORY` | `262144` | Bytes of receive log retained in PSRAM |
| `C62_PCLINK` | `ON` | PC link over programming cable (audio, status, APRS KISS bridge, console; needs `C62_TETRA_LOG`) |
| `C62_WIDE_RX` | `ON` | Widest documented BK4819 RX channel filter (`REG_43 = 0x7e28`) |
| `C62_CHANNELS` | empty | Build `channels.bin` alongside the firmware from the given header path |
| `C62_BASEBAND_DUMP` | `OFF` | Stream/burst raw 48 kHz RX baseband over UART (needs `C62_TETRA_LOG=OFF`) |
| `C62_BASEBAND_DUMP_BAUD` | `115200` | UART baud rate for baseband dump |
| `C62_BASEBAND_DUMP_BURST` | `ON` | Record 1 MiB bursts to PSRAM (gapless at 115200 baud) |
| `C62_BASEBAND_DUMP_FORMAT` | `1` | `1` = 16-bit PCM, `2` = 12-bit packed |
| `C62_REMOTE` | `OFF` | Automated test remote control over cable (disables PTT; needs `C62_BASEBAND_DUMP=ON`) |
| `C62_REG43_SWEEP` | `OFF` | Cycle BK4819 `REG_43` test values in M17 RX |
| `C62_REG43_SWEEP_MS` | `1400` | Dwell time per `REG_43` sweep step (ms) |

---

## Credits & License

Ultra 62 is licensed under **GPL-3.0-or-later** and stands on the shoulders of
an incredible open-source radio community:

- **RSV ([ralfstingervip](https://github.com/ralfstingervip/Ultra62))** — Ultra
  62 firmware, Band Scope upgrades, APRS AFSK/AX.25 & KISS-TCP bridge, P25
  Phase 1 conventional/trunked RX & TX, YSF DN/VW RX & DN TX, and the One-Click
  Web Flasher.
- **Jackson Zhou ([jkzh0u / Super62](https://github.com/jkzh0u/Super62))** —
  Super62 C62 firmware, TETRA receiver/following/roaming, DMR/NXDN stack, FM
  UX, instant replay, channel lists, and browser console.
- **Wojciech Kaczmarski ([SP5WWP](https://github.com/sp5wwp))** — Retevis C62
  port, M17, **[libtetra](https://github.com/sp5wwp/libtetra)**, and
  **[OpenACELP](https://github.com/sp5wwp/OpenACELP)**.
- **[OpenRTX Contributors](https://github.com/OpenRTX/OpenRTX)** — The
  open-source multi-radio firmware foundation.
- **[mbelib-neo](https://github.com/arancormonk/mbelib-neo)** — AMBE+2 and IMBE
  vocoder implementations used in full-voice builds.
