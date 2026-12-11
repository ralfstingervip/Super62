/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The graphical user interface (GUI) works by splitting the screen in
 * horizontal rows, with row height depending on vertical resolution.
 *
 * The general screen layout is composed by an upper status bar at the
 * top of the screen and a lower status bar at the bottom.
 * The central portion of the screen is filled by two big text/number rows
 * And a small row.
 *
 * Below is shown the row height for two common display densities.
 *
 *        160x128 display (MD380)            Recommended font size
 *      ┌─────────────────────────┐
 *      │  top_status_bar (16px)  │  8 pt (11 px) font with 2 px vertical padding
 *      │      top_pad (4px)      │  4 px padding
 *      │      Line 1 (20px)      │  8 pt (11 px) font with 4 px vertical padding
 *      │      Line 2 (20px)      │  8 pt (11 px) font with 4 px vertical padding
 *      │                         │
 *      │      Line 3 (40px)      │  16 pt (xx px) font with 6 px vertical padding
 *      │ RSSI+squelch bar (20px) │  20 px
 *      │      bottom_pad (4px)   │  4 px padding
 *      └─────────────────────────┘
 *
 *         128x64 display (GD-77)
 *      ┌─────────────────────────┐
 *      │  top_status_bar (11 px) │  6 pt (9 px) font with 1 px vertical padding
 *      │      top_pad (1px)      │  1 px padding
 *      │      Line 1 (10px)      │  6 pt (9 px) font without vertical padding
 *      │      Line 2 (10px)      │  6 pt (9 px) font with 2 px vertical padding
 *      │      Line 3 (18px)      │  12 pt (xx px) font with 0 px vertical padding
 *      │ RSSI+squelch bar (11px) │  11 px
 *      │      bottom_pad (1px)   │  1 px padding
 *      └─────────────────────────┘
 *
 *         128x48 display (RD-5R)
 *      ┌─────────────────────────┐
 *      │  top_status_bar (11 px) │  6 pt (9 px) font with 1 px vertical padding
 *      ├─────────────────────────┤  1 px line
 *      │      Line 2 (10px)      │  8 pt (11 px) font with 4 px vertical padding
 *      │      Line 3 (18px)      │  8 pt (11 px) font with 4 px vertical padding
 *      └─────────────────────────┘
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include "ui/ui_default.h"
#include "rtx/rtx.h"
#include "interfaces/platform.h"
#include "interfaces/display.h"
#include "interfaces/cps_io.h"
#include "interfaces/nvmem.h"
#include "interfaces/delays.h"
#include <string.h>
#include "core/battery.h"
#include "core/input.h"
#include "core/utils.h"
#include "hwconfig.h"
#include "core/voicePromptUtils.h"
#include "core/beeps.h"
#include "core/roger_beep.h"
#include "core/vox.h"
#include "core/bcast.h"
#include "core/dtmf.h"
#include "core/replay.h"
#include "interfaces/audio.h"
#include "protocols/TETRA/TetraCallRec.h"
#ifdef CONFIG_FAST_COPY
#include "core/fast_copy.h"
#include "interfaces/radio.h"
#endif
#ifdef CONFIG_SPECTRUM
#include "core/spectrum.h"
#endif
#ifdef CONFIG_APRS
#include "core/aprs.h"
#endif
#ifdef CONFIG_MEMCH
#include "core/memch.h"
#endif
#ifdef CONFIG_TETRA
#include "protocols/TETRA/TetraConfig.h"
#include "protocols/TETRA/TetraIds.h"
#include "protocols/TETRA/TetraStatus.h"
#include "protocols/TETRA/TetraSpeech.h"
#endif
#ifdef CONFIG_DMR_RX
#include "protocols/DMR/DmrStatus.h"
#include "protocols/DMR/DmrSpeech.h"
#endif
#ifdef CONFIG_NXDN_RX
#include "protocols/NXDN/NxdnStatus.h"
#endif
#ifdef CONFIG_DMR_TX
#include "protocols/DMR/DmrTx.h"
#endif
#ifdef CONFIG_NXDN_TX
#include "protocols/NXDN/NxdnTx.h"
#endif
#ifdef CONFIG_P25
#include "protocols/P25/P25Status.h"
#include "protocols/P25/P25Speech.h"
#ifdef CONFIG_P25_TX
#include "protocols/P25/P25Tx.h"
#endif
#endif
#ifdef CONFIG_YSF
#include "protocols/YSF/YsfStatus.h"
#include "protocols/YSF/YsfSpeech.h"
#ifdef CONFIG_YSF_TX
#include "protocols/YSF/YsfTx.h"
#endif
#endif
#ifdef CONFIG_DSTAR
#include "protocols/DSTAR/DstarStatus.h"
#include "protocols/DSTAR/DstarSpeech.h"
#ifdef CONFIG_DSTAR_TX
#include "protocols/DSTAR/DstarTx.h"
#endif
#endif
#if defined(CONFIG_CHLIST) || defined(CONFIG_P25)
#include "core/chlist.h"
#endif
#ifdef CONFIG_CHEDITS
#include "core/chedits.h"
#endif
#if defined(CONFIG_TETRA) && defined(CONFIG_TETRA_LOG)
#include "protocols/TETRA/TetraLog.h"
#endif

/* UI main screen functions, their implementation is in "ui_main.c" */
extern void _ui_drawMainBackground();
extern void _ui_drawMainTop(ui_state_t* ui_state);
extern void _ui_drawVFOMiddle();
extern void _ui_drawMEMMiddle();
extern void _ui_drawVFOBottom();
extern void _ui_drawMEMBottom();
extern void _ui_drawMainVFO(ui_state_t* ui_state);
extern void _ui_drawMainVFOInput(ui_state_t* ui_state);
extern void _ui_drawMainMEM(ui_state_t* ui_state);
/* UI menu functions, their implementation is in "ui_menu.c" */
extern void _ui_drawMenuTop(ui_state_t* ui_state);
extern void _ui_drawMenuBank(ui_state_t* ui_state);
extern void _ui_drawMenuChannel(ui_state_t* ui_state);
#ifdef UI_CALL_HISTORY
/* In ui_menu.c: Menu > Saved calls */
extern void _ui_drawCallsMenu(ui_state_t *ui_state);
extern int _ui_getCallsMenuEntry(char *buf, uint8_t max_len, uint8_t index);
#endif
/* In ui_menu.c: Menu > Channels by mode */
extern int _ui_channelOfMode(uint8_t mode, uint8_t n);
extern int _ui_channelModeAt(uint8_t n);
extern int _ui_channelModeIndex(uint8_t mode);
extern int _ui_getContactName(char *buf, uint8_t max_len, uint8_t index);
extern void _ui_drawMenuContacts(ui_state_t* ui_state);
#ifdef CONFIG_GPS
extern void _ui_drawMenuGPS();
extern void _ui_drawSettingsGPS(ui_state_t* ui_state);
#endif
extern void _ui_drawSettingsAccessibility(ui_state_t* ui_state);
extern void _ui_drawMenuSettings(ui_state_t* ui_state);
extern void _ui_drawMenuBackupRestore(ui_state_t* ui_state);
extern void _ui_drawMenuBackup(ui_state_t* ui_state);
extern void _ui_drawMenuRestore(ui_state_t* ui_state);
extern void _ui_drawMenuInfo(ui_state_t* ui_state);
extern void _ui_drawMenuAbout(ui_state_t* ui_state);
#ifdef CONFIG_RTC
extern void _ui_drawSettingsTimeDate();
extern void _ui_drawSettingsTimeDateSet(ui_state_t* ui_state);
#endif
extern void _ui_drawSettingsDisplay(ui_state_t* ui_state);
extern void _ui_drawSettingsM17(ui_state_t* ui_state);
extern void _ui_drawSettingsFM(ui_state_t* ui_state);
extern void _ui_drawSettingsVoicePrompts(ui_state_t* ui_state);
extern void _ui_drawSettingsReset2Defaults(ui_state_t* ui_state);
extern void _ui_drawSettingsRadio(ui_state_t* ui_state);
extern void _ui_drawDwMenu(ui_state_t *ui_state);
#ifdef CONFIG_SCAN
extern void _ui_drawRangeScanMenu(ui_state_t *ui_state);
extern void _ui_drawRangeScan(ui_state_t *ui_state);
#endif
#ifdef CONFIG_MEMCH
extern void _ui_drawCheditList(ui_state_t *ui_state);
extern void _ui_drawCheditAction(ui_state_t *ui_state);
extern void _ui_drawCheditForm(ui_state_t *ui_state);
#endif
extern bool _ui_drawMacroMenu(ui_state_t* ui_state);
extern void _ui_reset_menu_anouncement_tracking();
// TODO: get these from ui strings / currentLanguage
const char *menu_items[] =
{
    "Settings",
#ifndef CONFIG_CHLIST
    "Banks",
#endif
    "Channels",
    "Contacts",
#ifdef CONFIG_GPS
    "GPS",
#endif
#ifdef CONFIG_BCAST_FM
    "FM radio",
#endif
#ifdef CONFIG_SPECTRUM
    "Band scope",
#endif
#ifdef CONFIG_APRS
    "APRS",
#endif
    "Dual watch",
#ifdef CONFIG_SCAN
    "Range scan",
#endif
#ifdef CONFIG_MEMCH
    "Channel edit",
#endif
#ifdef CONFIG_TETRA
    "Messages",
    "Activity",
#endif
#ifdef CONFIG_SELFTEST
    "Self test",
#endif
#ifdef CONFIG_TETRA
    "Field test",
#endif
    "Info",
    "About"
};

const char *settings_items[] =
{
    "Display",
#ifdef CONFIG_RTC
    "Time & Date",
#endif
#ifdef CONFIG_GPS
    "GPS",
#endif
    "Radio",
    "Repeater",
#ifdef CONFIG_M17
    "M17",
#endif
    "FM",
#ifdef CONFIG_TETRA
    "TETRA",
#endif
#ifdef CONFIG_DMR_RX
    "DMR",
#endif
#ifdef CONFIG_NXDN_RX
    "NXDN",
#endif
#ifdef CONFIG_P25
    "P25",
#endif
#ifdef CONFIG_YSF
    "YSF",
#endif
#ifdef CONFIG_DSTAR
    "D-STAR",
#endif
    "Accessibility",
    "Default Settings"
};

const char *display_items[] =
{
#ifdef CONFIG_SCREEN_BRIGHTNESS
    "Brightness",
#endif
#ifdef CONFIG_SCREEN_CONTRAST
    "Contrast",
#endif
    "Screen off timer",
    "Dim timer",
    "Dim level",
    "Battery"
};

#ifdef CONFIG_GPS
const char *settings_gps_items[] =
{
    "GPS Enabled",
#ifdef CONFIG_RTC
    "GPS Set Time",
    "UTC Timezone"
#endif
};
#endif

const char *settings_radio_items[] =
{
    "Offset",
    "Direction",
    "Step",
#ifdef CONFIG_ROGER_BEEP
    "Talk permit",
    "Roger beep",
#endif
#ifdef CONFIG_VOX
    "VOX",
    "VOX delay",
#endif
#ifdef CONFIG_SCAN
    "Scan resume",
    "Scan",
#endif
};

const char * settings_m17_items[] =
{
    "Callsign",
    "Meta Txt",
    "CAN",
    "CAN RX Check",
#ifdef CONFIG_TETRA_CALLREC
    "Save calls",
#endif
};

const char* settings_fm_items[] =
{
    "Squelch",
    "Width",
    "Power",
    "Tone mode",
    "TX tone",
    "RX tone",
#ifdef CONFIG_DTMF
    "# in TX",
#endif
#ifdef CONFIG_MEMCH
    "Memory",
#endif
#ifdef CONFIG_TETRA_CALLREC
    "Save calls",
#endif
};

#ifdef CONFIG_DMR_RX
const char *settings_dmr_items[] =
{
    "RX timeslot",
    "RX colour code",
#ifdef CONFIG_DMR_TX
    "TX colour code",
    "Talkgroup",
    "Radio ID",
    "Power",
#endif
#ifdef CONFIG_TETRA_CALLREC
    "Save calls",
#endif
};
#endif

#ifdef CONFIG_NXDN_RX
const char *settings_nxdn_items[] =
{
    "RAN",
    "Follow calls",
    "Encrypted",
#ifdef CONFIG_NXDN_TX
    "TX RAN",
    "Talkgroup",
    "Unit ID",
    "Power",
#endif
#ifdef CONFIG_TETRA_CALLREC
    "Save calls",
#endif
};
#endif

#ifdef CONFIG_P25
const char *settings_p25_items[] =
{
    "NAC filter",
    "Trunk follow",
    "Encrypted",
#ifdef CONFIG_P25_TX
    "TX NAC",
    "Talkgroup",
    "Radio ID",
    "Power",
#endif
};
#endif

#ifdef CONFIG_YSF
const char *settings_ysf_items[] =
{
    "DG-ID",
#ifdef CONFIG_YSF_TX
    "TX DG-ID",
    "Callsign",
    "Radio ID",
    "Power",
#endif
};
#endif

#ifdef CONFIG_DSTAR
const char *settings_dstar_items[] =
{
#ifdef CONFIG_DSTAR_TX
    "UR",
    "RPT1",
    "RPT2",
    "Power",
#else
    "Mode",
#endif
};
#endif

#ifdef CONFIG_TETRA
const char *settings_tetra_items[] =
{
    "Follow calls",
    "Late join",
    "Cell tracking",
    "Alarm beep",
    "Keep filter",
    "Last call",
#ifdef CONFIG_TETRA_CALLREC
    "Save calls",
#endif
#ifdef CONFIG_TETRA_AFC
    "Freq. correct",
#endif
};
#endif

const char * settings_accessibility_items[] =
{
    "Macro Latch",
    "Voice",
    "Phonetic"
};

const char *backup_restore_items[] =
{
    "Backup",
    "Restore"
};

const char *info_items[] =
{
    "",
    "Bat. Voltage",
    "Bat. Charge",
    "RSSI",
    "Used heap",
    "Band",
    "VHF",
    "UHF",
#ifndef PLATFORM_C62
    "Hw Version", /* The C62 has no revision to read */
#endif
#ifdef PLATFORM_TTWRPLUS
    "Radio",
    "Radio FW",
#endif
};

const char *authors[] =
{
#if defined(CONFIG_TETRA) || defined(CONFIG_SPLASH_LOGO)
    "Ultra 62 by:",
    "RSV",
    "Super62 by:",
    "Jackson Zhou",
    "jkzhou.ca",
    "C62 & TETRA:",
    "SP5WWP",
    "OpenRTX by:",
#endif
    "Niccolo' IU2KIN",
    "Silvano IU2KWO",
    "Federico IU2NUO",
    "Fred IU2NRO",
    "Joseph VK7JS",
    "Morgan ON4MOD",
    "Marco DM4RCO"
};

static const char *symbols_ITU_T_E161[] =
{
    " 0",
    ",.?1",
    "abc2ABC",
    "def3DEF",
    "ghi4GHI",
    "jkl5JKL",
    "mno6MNO",
    "pqrs7PQRS",
    "tuv8TUV",
    "wxyz9WXYZ",
    "-/*",
    "#"
};

static const char *symbols_ITU_T_E161_callsign[] =
{
    "0 ",
    "1",
    "ABC2",
    "DEF3",
    "GHI4",
    "JKL5",
    "MNO6",
    "PQRS7",
    "TUV8",
    "WXYZ9",
    "-/",
    ""
};

// Calculate number of menu entries
const uint8_t menu_num = sizeof(menu_items)/sizeof(menu_items[0]);
const uint8_t settings_num = sizeof(settings_items)/sizeof(settings_items[0]);

/*
 * The Settings menu as shown: the modes' pages first, the one of the mode in
 * use at the top, then the rest
 */
static const uint8_t settingsModeItems[] = { S_FM,
#ifdef CONFIG_M17
                                             S_M17,
#endif
#ifdef CONFIG_TETRA
                                             S_TETRA,
#endif
#ifdef CONFIG_DMR_RX
                                             S_DMR,
#endif
#ifdef CONFIG_NXDN_RX
                                             S_NXDN,
#endif
#ifdef CONFIG_P25
                                             S_P25,
#endif
#ifdef CONFIG_YSF
                                             S_YSF,
#endif
#ifdef CONFIG_DSTAR
                                             S_DSTAR,
#endif
                                           };
static const uint8_t settingsModeOf[] = { OPMODE_FM,
#ifdef CONFIG_M17
                                          OPMODE_M17,
#endif
#ifdef CONFIG_TETRA
                                          OPMODE_TETRA,
#endif
#ifdef CONFIG_DMR_RX
                                          OPMODE_DMR,
#endif
#ifdef CONFIG_NXDN_RX
                                          OPMODE_NXDN,
#endif
#ifdef CONFIG_P25
                                          OPMODE_P25,
#endif
#ifdef CONFIG_YSF
                                          OPMODE_YSF,
#endif
#ifdef CONFIG_DSTAR
                                          OPMODE_DSTAR,
#endif
                                        };
static const uint8_t settingsOtherItems[] = { S_RADIO, S_REPEATER,
                                              S_DISPLAY,
#ifdef CONFIG_RTC
                                              S_TIMEDATE,
#endif
#ifdef CONFIG_GPS
                                              S_GPS,
#endif
                                              S_ACCESSIBILITY,
                                              S_RESET2DEFAULTS };

uint8_t _ui_settingsItemAt(uint8_t row, uint8_t mode)
{
    const uint8_t nModes = sizeof(settingsModeItems);
    if(row >= nModes)
    {
        row -= nModes;
        return (row < sizeof(settingsOtherItems)) ? settingsOtherItems[row]
                                                  : S_RESET2DEFAULTS;
    }
    uint8_t first = 0;
    while((first < nModes) && (settingsModeOf[first] != mode))
        first++;
    if(first == nModes)
        return settingsModeItems[row];
    if(row == 0)
        return settingsModeItems[first];
    row--;
    if(row >= first)
        row++;
    return settingsModeItems[row];
}
const uint8_t display_num = sizeof(display_items)/sizeof(display_items[0]);
#ifdef CONFIG_GPS
const uint8_t settings_gps_num = sizeof(settings_gps_items)/sizeof(settings_gps_items[0]);
#endif
const uint8_t settings_radio_num = sizeof(settings_radio_items)/sizeof(settings_radio_items[0]);

/* Settings > Repeater: the first two items of Settings > Radio's list */
#define REPEATER_ROWS 2

uint8_t _ui_radioItemAt(uint8_t screen, uint8_t row)
{
    if(screen == SETTINGS_REPEATER)
        return (row == 0) ? R_OFFSET : R_DIRECTION;
    return (uint8_t)(row + REPEATER_ROWS);
}

uint8_t _ui_radioRows(uint8_t screen)
{
    if(screen == SETTINGS_REPEATER)
        return REPEATER_ROWS;
    return (uint8_t)(settings_radio_num - REPEATER_ROWS);
}
#ifdef CONFIG_M17
const uint8_t settings_m17_num = sizeof(settings_m17_items)/sizeof(settings_m17_items[0]);
#endif
const uint8_t settings_fm_num = sizeof(settings_fm_items) / sizeof(settings_fm_items[0]);
#ifdef CONFIG_MEMCH
const char *settings_memory_items[] =
{
    "Go to channel",
    "Save current here",
    "Rename",
    "Delete"
};
const uint8_t settings_memory_num = sizeof(settings_memory_items) / sizeof(settings_memory_items[0]);
#endif
#ifdef CONFIG_DMR_RX
const uint8_t settings_dmr_num = sizeof(settings_dmr_items) / sizeof(settings_dmr_items[0]);
#endif
#ifdef CONFIG_NXDN_RX
const uint8_t settings_nxdn_num = sizeof(settings_nxdn_items) / sizeof(settings_nxdn_items[0]);
#endif
#ifdef CONFIG_P25
const uint8_t settings_p25_num = sizeof(settings_p25_items) / sizeof(settings_p25_items[0]);
#endif
#ifdef CONFIG_YSF
const uint8_t settings_ysf_num = sizeof(settings_ysf_items) / sizeof(settings_ysf_items[0]);
#endif
#ifdef CONFIG_DSTAR
const uint8_t settings_dstar_num = sizeof(settings_dstar_items) / sizeof(settings_dstar_items[0]);
#endif
const uint8_t settings_accessibility_num = sizeof(settings_accessibility_items)/sizeof(settings_accessibility_items[0]);
#ifdef CONFIG_TETRA
const uint8_t settings_tetra_num = sizeof(settings_tetra_items)/sizeof(settings_tetra_items[0]);
#endif
const uint8_t backup_restore_num = sizeof(backup_restore_items)/sizeof(backup_restore_items[0]);
const uint8_t info_num = sizeof(info_items)/sizeof(info_items[0]);
const uint8_t author_num = sizeof(authors)/sizeof(authors[0]);

const color_t color_black = {0, 0, 0, 255};
const color_t color_grey = {60, 60, 60, 255};
const color_t color_white = {255, 255, 255, 255};
const color_t yellow_fab413 = {250, 180, 19, 255};

layout_t layout;
state_t last_state;
bool macro_latched;
static ui_state_t ui_state;
static bool macro_menu = false;
static bool layout_ready = false;
static bool redraw_needed = true;

static bool standby = false;
static bool dimmed = false;
static long long last_event_tick = 0;

// UI event queue
static uint8_t evQueue_rdPos;
static uint8_t evQueue_wrPos;
static event_t evQueue[MAX_NUM_EVENTS];


static void _ui_calculateLayout(layout_t *layout)
{
    // Horizontal line height
    static const uint16_t hline_h = 1;
    // Compensate for fonts printing below the start position
    static const uint16_t text_v_offset = 1;

    // Calculate UI layout depending on vertical resolution
    // Tytera MD380, MD-UV380
    #if CONFIG_SCREEN_HEIGHT > 127

    // Height and padding shown in diagram at beginning of file
    static const uint16_t top_h = 16;
    static const uint16_t top_pad = 4;
    static const uint16_t line1_h = 20;
    static const uint16_t line2_h = 20;
    static const uint16_t line3_h = 20;
    static const uint16_t line3_large_h = 40;
    static const uint16_t line4_h = 20;
    static const uint16_t menu_h = 16;
    static const uint16_t bottom_h = 23;
    static const uint16_t bottom_pad = top_pad;
    static const uint16_t status_v_pad = 2;
    static const uint16_t small_line_v_pad = 2;
    static const uint16_t big_line_v_pad = 6;
    static const uint16_t horizontal_pad = 4;

    // Top bar font: 8 pt
    static const fontSize_t   top_font = FONT_SIZE_8PT;
    static const symbolSize_t top_symbol_size = SYMBOLS_SIZE_8PT;
    // Text line font: 8 pt
    static const fontSize_t line1_font = FONT_SIZE_8PT;
    static const symbolSize_t line1_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t line2_font = FONT_SIZE_8PT;
    static const symbolSize_t line2_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t line3_font = FONT_SIZE_8PT;
    static const symbolSize_t line3_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t line4_font = FONT_SIZE_8PT;
    static const symbolSize_t line4_symbol_size = SYMBOLS_SIZE_8PT;
    // Message font
    const fontSize_t message_font = FONT_SIZE_6PT;
    // Frequency line font: 16 pt
    static const fontSize_t line3_large_font = FONT_SIZE_16PT;
    // Bottom bar font: 8 pt
    static const fontSize_t bottom_font = FONT_SIZE_8PT;
    // TimeDate/Frequency input font
    static const fontSize_t input_font = FONT_SIZE_12PT;
    // Menu font
    static const fontSize_t menu_font = FONT_SIZE_8PT;

    // Radioddity GD-77
    #elif CONFIG_SCREEN_HEIGHT > 63

    // Height and padding shown in diagram at beginning of file
    static const uint16_t top_h = 11;
    static const uint16_t top_pad = 1;
    static const uint16_t line1_h = 10;
    static const uint16_t line2_h = 10;
    static const uint16_t line3_h = 10;
    static const uint16_t line3_large_h = 16;
    static const uint16_t line4_h = 10;
    static const uint16_t menu_h = 10;
    static const uint16_t bottom_h = 15;
    static const uint16_t bottom_pad = 0;
    static const uint16_t status_v_pad = 1;
    static const uint16_t small_line_v_pad = 1;
    static const uint16_t big_line_v_pad = 0;
    static const uint16_t horizontal_pad = 4;

    // Top bar font: 6 pt
    static const fontSize_t   top_font = FONT_SIZE_6PT;
    static const symbolSize_t top_symbol_size = SYMBOLS_SIZE_6PT;
    // Middle line fonts: 5, 8, 8 pt
    static const fontSize_t line1_font = FONT_SIZE_6PT;
    static const symbolSize_t line1_symbol_size = SYMBOLS_SIZE_6PT;
    static const fontSize_t line2_font = FONT_SIZE_6PT;
    static const symbolSize_t line2_symbol_size = SYMBOLS_SIZE_6PT;
    static const fontSize_t line3_font = FONT_SIZE_6PT;
    static const symbolSize_t line3_symbol_size = SYMBOLS_SIZE_6PT;
    static const fontSize_t line3_large_font = FONT_SIZE_10PT;
    static const fontSize_t line4_font = FONT_SIZE_6PT;
    static const symbolSize_t line4_symbol_size = SYMBOLS_SIZE_6PT;
    // Message font
    const fontSize_t message_font = FONT_SIZE_6PT;
    // Bottom bar font: 6 pt
    static const fontSize_t bottom_font = FONT_SIZE_6PT;
    // TimeDate/Frequency input font
    static const fontSize_t input_font = FONT_SIZE_8PT;
    // Menu font
    static const fontSize_t menu_font = FONT_SIZE_6PT;

    // Radioddity RD-5R
    #elif CONFIG_SCREEN_HEIGHT > 47

    // Height and padding shown in diagram at beginning of file
    static const uint16_t top_h = 11;
    static const uint16_t top_pad = 1;
    static const uint16_t line1_h = 0;
    static const uint16_t line2_h = 10;
    static const uint16_t line3_h = 10;
    static const uint16_t line3_large_h = 18;
    static const uint16_t line4_h = 10;
    static const uint16_t menu_h = 10;
    static const uint16_t bottom_h = 0;
    static const uint16_t bottom_pad = 0;
    static const uint16_t status_v_pad = 1;
    static const uint16_t small_line_v_pad = 1;
    static const uint16_t big_line_v_pad = 0;
    static const uint16_t horizontal_pad = 4;

    // Top bar font: 6 pt
    static const fontSize_t   top_font = FONT_SIZE_6PT;
    static const symbolSize_t top_symbol_size = SYMBOLS_SIZE_6PT;
    // Middle line fonts: 16, 16
    static const fontSize_t line2_font = FONT_SIZE_6PT;
    static const fontSize_t line3_font = FONT_SIZE_6PT;
    static const fontSize_t line4_font = FONT_SIZE_6PT;
    static const fontSize_t line3_large_font = FONT_SIZE_12PT;
    // TimeDate/Frequency input font
    static const fontSize_t input_font = FONT_SIZE_8PT;
    // Menu font
    static const fontSize_t menu_font = FONT_SIZE_6PT;
    // Message font
    const fontSize_t message_font = FONT_SIZE_6PT;
    // Not present on this resolution
    static const fontSize_t line1_font = 0;
    static const fontSize_t bottom_font = 0;

    #else
    #error Unsupported vertical resolution!
    #endif

    // Calculate printing positions
    static const uint16_t top_pos   = top_h - status_v_pad - text_v_offset;
    static const uint16_t line1_pos = top_h + top_pad + line1_h - small_line_v_pad - text_v_offset;
    static const uint16_t line2_pos = top_h + top_pad + line1_h + line2_h - small_line_v_pad - text_v_offset;
    static const uint16_t line3_pos = top_h + top_pad + line1_h + line2_h + line3_h - small_line_v_pad - text_v_offset;
    static const uint16_t line4_pos = top_h + top_pad + line1_h + line2_h + line3_h + line4_h - small_line_v_pad - text_v_offset;
    static const uint16_t line3_large_pos = top_h + top_pad + line1_h + line2_h + line3_large_h - big_line_v_pad - text_v_offset;
    static const uint16_t bottom_pos = CONFIG_SCREEN_HEIGHT - bottom_pad - status_v_pad - text_v_offset;

    layout_t new_layout =
    {
        hline_h,
        top_h,
        line1_h,
        line2_h,
        line3_h,
        line3_large_h,
        line4_h,
        menu_h,
        bottom_h,
        bottom_pad,
        status_v_pad,
        horizontal_pad,
        text_v_offset,
        {horizontal_pad, top_pos},
        {horizontal_pad, line1_pos},
        {horizontal_pad, line2_pos},
        {horizontal_pad, line3_pos},
        {horizontal_pad, line3_large_pos},
        {horizontal_pad, line4_pos},
        {horizontal_pad, bottom_pos},
        top_font,
        top_symbol_size,
        line1_font,
        line1_symbol_size,
        line2_font,
        line2_symbol_size,
        line3_font,
        line3_symbol_size,
        line3_large_font,
        line4_font,
        line4_symbol_size,
        bottom_font,
        input_font,
        menu_font,
        message_font
    };

    memcpy(layout, &new_layout, sizeof(layout_t));
}

static void _ui_drawLowBatteryScreen()
{
    gfx_clearScreen();
    uint16_t bat_width = CONFIG_SCREEN_WIDTH / 2;
    uint16_t bat_height = CONFIG_SCREEN_HEIGHT / 3;
    point_t bat_pos = {CONFIG_SCREEN_WIDTH / 4, CONFIG_SCREEN_HEIGHT / 8};
    gfx_drawBattery(bat_pos, bat_width, bat_height, 10);
    point_t text_pos_1 = {0, CONFIG_SCREEN_HEIGHT * 2 / 3};
    point_t text_pos_2 = {0, CONFIG_SCREEN_HEIGHT * 2 / 3 + 16};

    gfx_print(text_pos_1,
              FONT_SIZE_6PT,
              TEXT_ALIGN_CENTER,
              color_white,
              currentLanguage->forEmergencyUse);
    gfx_print(text_pos_2,
              FONT_SIZE_6PT,
              TEXT_ALIGN_CENTER,
              color_white,
              currentLanguage->pressAnyButton);
}

static freq_t _ui_freq_add_digit(freq_t freq, uint8_t pos, uint8_t number)
{
    freq_t coefficient = 100;
    for(uint8_t i=0; i < FREQ_DIGITS - pos; i++)
    {
        coefficient *= 10;
    }
    return freq += number * coefficient;
}

#ifdef CONFIG_RTC
static void _ui_timedate_add_digit(datetime_t *timedate, uint8_t pos,
                                   uint8_t number)
{
    vp_flush();
    vp_queueInteger(number);
    if (pos == 2 || pos == 4)
        vp_queuePrompt(PROMPT_SLASH);
    // just indicates separation of date and time.
    if (pos==6) // start of time.
        vp_queueString("hh:mm", vpAnnounceCommonSymbols|vpAnnounceLessCommonSymbols);
    if (pos == 8)
        vp_queuePrompt(PROMPT_COLON);
    vp_play();

    switch(pos)
    {
        // Set date
        case 1:
            timedate->date += number * 10;
            break;
        case 2:
            timedate->date += number;
            break;
        // Set month
        case 3:
            timedate->month += number * 10;
            break;
        case 4:
            timedate->month += number;
            break;
        // Set year
        case 5:
            timedate->year += number * 10;
            break;
        case 6:
            timedate->year += number;
            break;
        // Set hour
        case 7:
            timedate->hour += number * 10;
            break;
        case 8:
            timedate->hour += number;
            break;
        // Set minute
        case 9:
            timedate->minute += number * 10;
            break;
        case 10:
            timedate->minute += number;
            break;
    }
}
#endif

static bool _ui_freq_check_limits(freq_t freq)
{
    bool valid = false;
    const hwInfo_t* hwinfo = platform_getHwInfo();
    if(hwinfo->vhf_band)
    {
        // hwInfo_t frequencies are in MHz
        if(freq >= (hwinfo->vhf_minFreq * 1000000) &&
           freq <= (hwinfo->vhf_maxFreq * 1000000))
        valid = true;
    }
    if(hwinfo->uhf_band)
    {
        // hwInfo_t frequencies are in MHz
        if(freq >= (hwinfo->uhf_minFreq * 1000000) &&
           freq <= (hwinfo->uhf_maxFreq * 1000000))
        valid = true;
    }
    return valid;
}

static bool _ui_channel_valid(channel_t* channel)
{
return _ui_freq_check_limits(channel->rx_frequency) &&
       _ui_freq_check_limits(channel->tx_frequency);
}

static bool _ui_drawDarkOverlay()
{
    color_t alpha_grey = {0, 0, 0, 255};
    point_t origin = {0, 0};
    gfx_drawRect(origin, CONFIG_SCREEN_WIDTH, CONFIG_SCREEN_HEIGHT, alpha_grey, true);
    return true;
}

#ifdef CONFIG_CHEDITS
/* The memory channel loaded, as loaded, to see it changed */
static int32_t editedIndex = -1;
static channel_t editedChannel;
#endif

/**
 * The number memory mode shows for a channel: its place among the channels
 * of its mode, from 1 (FM channels 20 to 30 of the list are FM 1 to 11).
 * Without memory by mode (no FM screen), its place in the list.
 *
 * @param idx: its index in memory mode (in the bank, if one is active).
 */
static uint16_t _ui_numberInMode(int32_t idx, uint8_t mode)
{
#ifdef CONFIG_UI_FM_SCREEN
    channel_t ch;
    uint16_t n = 0;
    for (int32_t i = 0; i <= idx; i++) {
        int32_t k = state.bank_enabled ? cps_readBankData(state.bank, i) : i;
        if (cps_readChannel(&ch, k) == -1)
            break;
        if (ch.mode == mode)
            n++;
    }
    return n;
#else
    (void) mode;
    return (uint16_t)(idx + 1);
#endif
}

/**
 * The index of a mode's channel from its number (_ui_numberInMode()).
 *
 * @return -1 if the mode has fewer channels.
 */
static int32_t _ui_indexOfNumber(uint16_t number, uint8_t mode)
{
#ifdef CONFIG_UI_FM_SCREEN
    channel_t ch;
    uint16_t n = 0;
    uint16_t count = 4096;
    if (state.bank_enabled) {
        bankHdr_t bank = { 0 };
        cps_readBankHeader(&bank, state.bank);
        count = bank.ch_count;
    }
    for (int32_t i = 0; i < count; i++) {
        int32_t k = state.bank_enabled ? cps_readBankData(state.bank, i) : i;
        if (cps_readChannel(&ch, k) == -1)
            break;
        if ((ch.mode == mode) && (++n == number))
            return i;
    }
    return -1;
#else
    (void) mode;
    return (int32_t)number - 1;
#endif
}

#ifdef CONFIG_P25
static void _ui_p25ApplySettings(void);
static void _ui_p25VfoFreqChanged(channel_t *ch);
#endif
#ifdef CONFIG_YSF
static void _ui_ysfApplySettings(void);
#endif

static int _ui_fsm_loadChannel(int16_t channel_index, bool *sync_rtx)
{
    channel_t channel;
    int32_t selected_channel = channel_index;
    // If a bank is active, get index from current bank
    if(state.bank_enabled)
    {
        bankHdr_t bank = { 0 };
        cps_readBankHeader(&bank, state.bank);
        if((channel_index < 0) || (channel_index >= bank.ch_count))
            return -1;
        channel_index = cps_readBankData(state.bank, channel_index);
    }

    int result = cps_readChannel(&channel, channel_index);
    // Read successful and channel is valid
    if((result != -1) && _ui_channel_valid(&channel))
    {
#ifdef CONFIG_CHEDITS
        // What was changed of it in the settings (core/chedits.h)
        chedits_apply((uint16_t)channel_index, &channel);
        editedIndex = channel_index;
        editedChannel = channel;
#endif
        // Set new channel index
        state.channel_index = selected_channel;
        state.channel_number = _ui_numberInMode(selected_channel,
                                                channel.mode);
        // Copy channel read to state
        state.channel = channel;
#ifdef CONFIG_P25
        if(state.channel.mode == OPMODE_P25)
            _ui_p25ApplySettings();
#endif
#ifdef CONFIG_YSF
        if(state.channel.mode == OPMODE_YSF)
            _ui_ysfApplySettings();
#endif
        *sync_rtx = true;
    }

    return result;
}

#ifdef CONFIG_CHEDITS
/**
 * A memory channel changed in the settings (width, power, tones) since it
 * was loaded: kept for the next time (core/chedits.h). A list channel's
 * edits are kept apart, a saved FM channel is saved again.
 */
static void _ui_noteChannelEdit(void)
{
    bool memory = (state.ui_screen == MAIN_MEM)
               || ((ui_state.last_main_state == MAIN_MEM)
                   && (state.ui_screen != MAIN_VFO));
    if(!memory || (editedIndex < 0)
       || (state.channel.rx_frequency != editedChannel.rx_frequency)
       || (memcmp(&state.channel, &editedChannel, sizeof(channel_t)) == 0))
        return;

    channel_t base;
#ifdef CONFIG_CHLIST
    if((size_t)editedIndex < chlist_channelCount())
    {
        if(cps_readChannel(&base, editedIndex) != -1)
            chedits_note((uint16_t)editedIndex, &base, &state.channel);
    }
#ifdef CONFIG_MEMCH
    else
    {
        int slot = memch_nth((uint16_t)(editedIndex - chlist_channelCount()));
        if(slot >= 0)
            chedits_noteSaved((uint16_t)slot, &state.channel);
    }
#endif
#endif
    (void)base;
    editedChannel = state.channel;
}
#endif

#ifndef CONFIG_UI_FM_SCREEN
static void _ui_fsm_confirmVFOInput(bool *sync_rtx)
{
    vp_flush();
    // Switch to TX input
    if(ui_state.input_set == SET_RX)
    {
        ui_state.input_set = SET_TX;
        // Reset input position
        ui_state.input_position = 0;
        // announce the rx frequency just confirmed with Enter.
        vp_queueFrequency(ui_state.new_rx_frequency);
        // defer playing till the end.
        // indicate that the user has moved to the tx freq field.
        vp_announceInputReceiveOrTransmit(true, vpqDefault);
    }
    else if(ui_state.input_set == SET_TX)
    {
        // Save new frequency setting
        // If TX frequency was not set, TX = RX
        if(ui_state.new_tx_frequency == 0)
        {
            ui_state.new_tx_frequency = ui_state.new_rx_frequency;
        }
        // Apply new frequencies if they are valid
        if(_ui_freq_check_limits(ui_state.new_rx_frequency) &&
           _ui_freq_check_limits(ui_state.new_tx_frequency))
        {
            state.channel.rx_frequency = ui_state.new_rx_frequency;
            state.channel.tx_frequency = ui_state.new_tx_frequency;
#ifdef CONFIG_P25
            _ui_p25VfoFreqChanged(&state.channel);
#endif
            *sync_rtx = true;
            // force init to clear any prompts in progress.
            // defer play because play is called at the end of the function
            //due to above freq queuing.
            vp_announceFrequencies(state.channel.rx_frequency,
                                   state.channel.tx_frequency, vpqInit);
        }
        else
        {
            vp_announceError(vpqInit);
        }

        state.ui_screen = MAIN_VFO;
    }

    vp_play();
}
#endif

#ifdef CONFIG_TETRA
/* In ui_main.c */
extern void _ui_tetraToggleLine1(void);
extern void _ui_drawTetraRecent(ui_state_t *ui_state);
extern void _ui_drawTetraFieldTest(ui_state_t *ui_state);
extern void _ui_drawSettingsTetra(ui_state_t *ui_state);
extern uint32_t _ui_tetraHoldCandidate(void);
extern void _ui_drawTetraRecentDetail(ui_state_t *ui_state);
extern void _ui_drawTetraMessages(ui_state_t *ui_state);
extern void _ui_drawTetraMessage(ui_state_t *ui_state);
extern void _ui_drawTetraActivity(ui_state_t *ui_state);
extern void _ui_drawTetraActivityDetail(ui_state_t *ui_state);
extern bool _ui_tetraCallActive(void);

/**
 * Hand the TETRA settings (Settings > TETRA) to the receiver.
 */
static void _ui_tetraApplySettings(void)
{
    tetraConfig_set(!state.settings.tetraFollowOff,
                    !state.settings.tetraJoinOff,
                    !state.settings.tetraRoamOff,
                    !state.settings.tetraAlarmOff);
#ifdef CONFIG_TETRA_CALLREC
    tetraCallRec_enable(state.settings.tetraSaveCalls);
    callRec_saveModes(state.settings.saveModes);
#endif
}

#ifdef CONFIG_TETRA_CALLREC
/** Save calls of a mode on or off (each mode's settings page) */
static void _ui_toggleSaveMode(uint8_t mode)
{
    state.settings.saveModes ^= (uint8_t)(1u << mode);
    callRec_saveModes(state.settings.saveModes);
}
#endif

/**
 * Remember the talkgroup filter for the next power on. A held talkgroup
 * is not kept: the filter before it is.
 */
static void _ui_tetraRememberFilter(void)
{
    size_t filter = tetraIds_selectedFilter();

    if (filter < tetraIds_filterCount())
        state.settings.tetraFilter = (uint8_t)filter;
}

/**
 * Change a TETRA setting.
 *
 * @param item: enum settingsTetraItems.
 * @param on: new value.
 */
static void _ui_changeTetraSetting(uint8_t item, bool on)
{
    switch (item) {
        case T_FOLLOW:
            state.settings.tetraFollowOff = !on;
            break;
        case T_JOIN:
            state.settings.tetraJoinOff = !on;
            break;
        case T_ROAM:
            state.settings.tetraRoamOff = !on;
            break;
        case T_ALARM_BEEP:
            state.settings.tetraAlarmOff = !on;
            break;
        case T_KEEP_FILTER:
            state.settings.tetraFilterReset = !on;
            break;
        case T_LAST_CALL:
            state.settings.tetraLastCallOff = !on;
            break;
#ifdef CONFIG_TETRA_CALLREC
        case T_SAVE_CALLS:
            // Off, All, Marked, Filter: up the next, down the one before
            if (on && state.settings.tetraSaveCalls + 1 < CALLREC_MODES)
                state.settings.tetraSaveCalls++;
            else if (!on && state.settings.tetraSaveCalls > 0)
                state.settings.tetraSaveCalls--;
            break;
#endif
#ifdef CONFIG_TETRA_AFC
        case T_AFC:
            state.settings.tetraAfcOff = !on;
            break;
#endif
        default:
            return;
    }
    _ui_tetraApplySettings();
}

/*
 * #, * or 0 pressed: its short action waits for the key to be released, so
 * that holding it for the long action does not do the short one first.
 */
static keyboard_t tetraPendingKey;

/**
 * Short press of # or *: next / previous talkgroup filter, or release a
 * held talkgroup. Of 0: recent calls. Of red: stop the call being heard,
 * or with none, search for the best signal.
 */
static void _ui_tetraShortKey(keyboard_t key)
{
    if(key == KEY_ESC)
    {
        struct tetraStatus ts;
        tetra_getStatus(&ts);
        /* A call shown, or its speech still playing out: stop it */
        if(ts.call || tetraSpeech_playing())
            tetraStatus_requestSkip();
        else
            tetraStatus_requestSearch();
    }
    else if(key == KEY_0)
    {
        ui_state.last_main_state = state.ui_screen;
        ui_state.menu_selected = 0;
        ui_state.calls_from_menu = false;
        _ui_callListMode(OPMODE_TETRA);
        state.ui_screen = TETRA_RECENT;
    }
    else if(tetraIds_held() != 0)
        tetraIds_release();
    else if(tetraIds_filterCount() > 1)
        tetraIds_stepFilter((key == KEY_HASH) ? 1 : -1);

    _ui_tetraRememberFilter();
}

/**
 * TETRA keys on the main screens:
 * - # / *, on release: next / previous talkgroup filter, or release a held
 *   talkgroup;
 * - long #: hold the current or last heard talkgroup, or release it;
 * - long *: switch line 1 between the last call heard and the signal;
 * - 0, on release: recent calls;
 * - red on release: stop the call being heard (until it ends), else search
 *   the known carriers for the best signal; long 0: that search;
 * - long red: left to the screen, VFO / memory mode.
 *
 * @return true if the key was used.
 */
static bool _ui_tetraKeys(kbd_msg_t msg)
{
    if(state.channel.mode != OPMODE_TETRA)
    {
        tetraPendingKey = 0;
        return false;
    }

    // # or * released before its long press: do the short action
    if((tetraPendingKey != 0) && ((msg.keys & tetraPendingKey) == 0))
    {
        _ui_tetraShortKey(tetraPendingKey);
        tetraPendingKey = 0;
        if(msg.keys == 0)
            return true;
    }

    if(msg.long_press)
    {
        if(msg.keys & KEY_HASH)
        {
            tetraPendingKey = 0;
            if(tetraIds_held() != 0)
                tetraIds_release();
            else
                tetraIds_hold(_ui_tetraHoldCandidate());
            return true;
        }
        if(msg.keys & KEY_STAR)
        {
            tetraPendingKey = 0;
            _ui_tetraToggleLine1();
            return true;
        }
        if(msg.keys & KEY_0)
        {
            tetraPendingKey = 0;
            tetraStatus_requestSearch();
            return true;
        }
        // Long red: the screen switches VFO / memory mode
        if(msg.keys & KEY_ESC)
            tetraPendingKey = 0;
        return false;
    }

    if(msg.keys & KEY_HASH)
        tetraPendingKey = KEY_HASH;
    else if(msg.keys & KEY_ESC)
        tetraPendingKey = KEY_ESC;
    else if(msg.keys & KEY_STAR)
        tetraPendingKey = KEY_STAR;
    else if(msg.keys & KEY_0)
        tetraPendingKey = KEY_0;
    else
        return false;

    return true;
}
#endif

#if defined(CONFIG_DMR_TX) || defined(CONFIG_P25_TX) || defined(CONFIG_YSF_TX) \
    || defined(CONFIG_DSTAR_TX) || defined(CONFIG_NXDN_TX)
static void _ui_changeFmSetting(uint8_t item, int step);
#endif

#ifdef CONFIG_DMR_RX
/* In ui_modes.c and ui_menu.c */
extern void _ui_drawDmrRecent(ui_state_t *ui_state);
extern void _ui_drawSettingsDmr(ui_state_t *ui_state);
extern void _ui_drawSettingsNxdn(ui_state_t *ui_state);

/**
 * Hand the DMR filters (Settings > DMR, # and *) to the receiver.
 */
static void _ui_dmrApplySettings(void)
{
    dmrStatus_setFilter(state.settings.dmrSlotFilter,
                        state.settings.dmrColourCode);
}

#ifdef CONFIG_DMR_TX
/** An ID or talkgroup one up or down, from 1 to DMR_TX_ID_MAX around */
static uint32_t _ui_stepDmrId(uint32_t id, int step)
{
    if ((step < 0) && (id <= 1))
        return DMR_TX_ID_MAX;
    if ((step > 0) && (id >= DMR_TX_ID_MAX))
        return 1;
    return id + step;
}
#endif

/**
 * Change a DMR setting.
 *
 * @param item: enum settingsDmrItems.
 * @param step: +1 or -1.
 */
static void _ui_changeDmrSetting(uint8_t item, int step)
{
    switch (item) {
#ifdef CONFIG_DMR_TX
        case DMR_TX_CC: {
            uint8_t cc = dmrTx_colourCode(state.settings.dmrTxCc);
            state.settings.dmrTxCc = (uint8_t)(((cc + 16 + step) % 16) + 1);
            return;
        }
        case DMR_TX_TG:
            state.settings.dmrTxTg =
                _ui_stepDmrId(dmrTx_talkgroup(state.settings.dmrTxTg), step);
            return;
        case DMR_TX_ID:
            state.settings.dmrTxId =
                _ui_stepDmrId(dmrTx_radioId(state.settings.dmrTxId), step);
            return;
        case DMR_POWER:
            _ui_changeFmSetting(FM_POWER, step);
            return;
#endif
#ifdef CONFIG_TETRA_CALLREC
        case DMR_SAVE_CALLS:
            _ui_toggleSaveMode(OPMODE_DMR);
            return;
#endif
        case DMR_TIMESLOT:
            state.settings.dmrSlotFilter =
                (uint8_t)((state.settings.dmrSlotFilter + 3 + step) % 3);
            break;
        case DMR_COLOUR_CODE:
            state.settings.dmrColourCode =
                (uint8_t)((state.settings.dmrColourCode + 17 + step) % 17);
            break;
        default:
            return;
    }
    _ui_dmrApplySettings();
}

#ifdef CONFIG_NXDN_RX
static void _ui_nxdnApplySettings(void)
{
    nxdnStatus_setFilter(state.settings.nxdnRan, state.settings.nxdnHideEnc,
                         !state.settings.nxdnNoFollow);
}

/**
 * Change an NXDN setting.
 *
 * @param item: enum settingsNxdnItems.
 * @param step: +1 or -1.
 */
static void _ui_changeNxdnSetting(uint8_t item, int step)
{
    switch (item) {
        case NXDN_RAN:
            state.settings.nxdnRan =
                (uint8_t)((state.settings.nxdnRan + 65 + step) % 65);
            break;
        case NXDN_FOLLOW:
            state.settings.nxdnNoFollow = !state.settings.nxdnNoFollow;
            break;
        case NXDN_ENCRYPTED:
            state.settings.nxdnHideEnc = !state.settings.nxdnHideEnc;
            break;
#ifdef CONFIG_NXDN_TX
        case NXDN_TX_RAN: {
            uint8_t ran = nxdnTx_ran(state.settings.nxdnTxRan);
            state.settings.nxdnTxRan = (uint8_t)(((ran + 64 + step) % 64) + 1);
            return;
        }
        case NXDN_TX_TG:
            state.settings.nxdnTxTg = (uint16_t)
                (nxdnTx_talkgroup(state.settings.nxdnTxTg) + step);
            if (state.settings.nxdnTxTg == 0)
                state.settings.nxdnTxTg = (step > 0) ? 1 : 65535;
            return;
        case NXDN_TX_ID:
            state.settings.nxdnTxId = (uint16_t)
                (nxdnTx_unitId(state.settings.nxdnTxId) + step);
            if (state.settings.nxdnTxId == 0)
                state.settings.nxdnTxId = (step > 0) ? 1 : 65535;
            return;
        case NXDN_POWER:
            _ui_changeFmSetting(FM_POWER, step);
            return;
#endif
#ifdef CONFIG_TETRA_CALLREC
        case NXDN_SAVE_CALLS:
            _ui_toggleSaveMode(OPMODE_NXDN);
            return;
#endif
        default:
            return;
    }
    _ui_nxdnApplySettings();
}
#endif

#ifdef UI_CALL_HISTORY
/* In ui_modes.c and ui_menu.c: the call history */
extern int _ui_historyCount(uint8_t mode);
extern const uint8_t callsMenuModes[];

/* The modes with a call history, in the order * and # step through: the
 * order of the modes (callsMenuModes in ui_menu.c is the same) */
static const uint8_t historyModes[] = { OPMODE_FM, OPMODE_M17,
                                         #ifdef CONFIG_TETRA
                                         OPMODE_TETRA,
                                         #endif
                                         OPMODE_DMR,
                                         #ifdef CONFIG_NXDN_RX
                                         OPMODE_NXDN,
                                         #endif
                                       };
#define HISTORY_MODES (sizeof(historyModes) / sizeof(historyModes[0]))

/**
 * Whether a mode's calls page is shown: its calls are saved (its Save calls
 * setting), or, for TETRA, the radio is in T mode (the calls heard)
 */
bool _ui_historyShown(uint8_t mode)
{
#ifdef CONFIG_TETRA
    if (mode == OPMODE_TETRA)
        return (state.settings.tetraSaveCalls != 0)
            || (state.channel.mode == OPMODE_TETRA);
#endif
    return (state.settings.saveModes & (1u << mode)) != 0;
}

/**
 * The calls page * (-1) or # (+1) goes to from a mode's, skipping the
 * modes not shown; the mode itself if it is the only one
 */
uint8_t _ui_historyNeighbour(uint8_t mode, int dir)
{
    size_t m = 0;
    while (m < HISTORY_MODES && historyModes[m] != mode)
        m++;
    if (m == HISTORY_MODES)
        m = 0;
    for (size_t i = 1; i <= HISTORY_MODES; i++) {
        size_t n = (m + HISTORY_MODES * 2 + dir * (int)i) % HISTORY_MODES;
        if (_ui_historyShown(historyModes[n]))
            return historyModes[n];
    }
    return mode;
}

/**
 * The calls of a mode, laid out as TETRA's (the calls list screen): from a
 * main screen, or from Menu > Saved calls
 */
static void _ui_historyShow(uint8_t mode, uint8_t back)
{
    _ui_callListMode(mode);
    ui_state.history_back = back;
    ui_state.calls_from_menu = (back == CALLS_MENU);
    ui_state.saved_delete_armed = false;
    ui_state.menu_selected = 0;
    state.ui_screen = TETRA_RECENT;
}

/**
 * 0 on a main screen: the calls of the mode in use, else of the first mode
 * whose calls are saved, else none (the page says how to save some)
 */
static void _ui_historyOpen(void)
{
    uint8_t mode = state.channel.mode;
    if (!_ui_historyShown(mode)) {
        mode = OPMODE_NONE;
        for (size_t m = 0; m < HISTORY_MODES; m++) {
            if (_ui_historyShown(historyModes[m])) {
                mode = historyModes[m];
                break;
            }
        }
    }
    ui_state.last_main_state = state.ui_screen;
    _ui_historyShow(mode, state.ui_screen);
}

#endif

/**
 * DMR keys on the main screens:
 * - #: timeslot shown, both, 1 or 2;
 * - *: only the colour code heard, or any again;
 * - 0: recent calls;
 * - red during a call (DMR and NXDN): stop it, until it ends; without one,
 *   red does what it does on the screen.
 *
 * @return true if the key was used.
 */
static bool _ui_dmrKeys(kbd_msg_t msg)
{
    if((msg.keys & KEY_ESC) && !msg.long_press)
    {
        if((state.channel.mode == OPMODE_DMR)
           && dmrStatus_stopCall(getTick()))
        {
            dmrSpeech_drop();
            return true;
        }
#ifdef CONFIG_NXDN_RX
        if((state.channel.mode == OPMODE_NXDN)
           && nxdnStatus_stopCall(getTick()))
        {
            dmrSpeech_drop();
            return true;
        }
#endif
    }

    if((state.channel.mode != OPMODE_DMR) || msg.long_press)
        return false;

    if(msg.keys & KEY_HASH)
    {
        _ui_changeDmrSetting(DMR_TIMESLOT, 1);
        return true;
    }
    if(msg.keys & KEY_STAR)
    {
        struct dmrStatus ds;
        dmr_getStatus(&ds);
        if(state.settings.dmrColourCode != 0)
            state.settings.dmrColourCode = 0;
        else if(ds.ccKnown)
            state.settings.dmrColourCode = ds.colourCode + 1;
        _ui_dmrApplySettings();
        return true;
    }
    if(msg.keys & KEY_0)
    {
        ui_state.last_main_state = state.ui_screen;
        ui_state.menu_selected = 0;
#ifdef UI_CALL_HISTORY
        _ui_historyOpen();
#else
        state.ui_screen = DMR_RECENT;
#endif
        return true;
    }
    return false;
}
#endif

#ifdef CONFIG_P25
/* In ui_modes.c and ui_menu.c */
extern void _ui_drawP25Recent(ui_state_t *ui_state);
extern void _ui_drawSettingsP25(ui_state_t *ui_state);

/**
 * Push the effective P25 NAC, follow, and encrypted-call filter to P25Status.
 * Uses the channel's rxNac when set, otherwise settings.p25Nac.
 */
static void _ui_p25ApplySettings(void)
{
    uint16_t nac = (state.channel.mode == OPMODE_P25
                    && state.channel.p25.rxNac != 0)
                       ? state.channel.p25.rxNac
                       : state.settings.p25Nac;
    p25Status_setFilter(nac, !state.settings.p25NoFollow,
                        state.settings.p25ShowEnc != 0);
}

/**
 * Update P25 site metadata and rx_only after changing a VFO frequency.
 */
static void _ui_p25VfoFreqChanged(channel_t *ch)
{
    if (ch->mode != OPMODE_P25)
        return;

    ch->p25.flags &= (uint8_t)~CHLIST_P25_CH_SITE;
    ch->p25.siteIdx = 0xFFu;
#ifdef CONFIG_CHLIST
    ch->rx_only =
        (chlist_p25SiteCcsForFreq(ch->rx_frequency, NULL, 0u) > 0u) ? 1 : 0;
#else
    ch->rx_only = 0;
#endif
}

/**
 * Change a P25 setting.
 *
 * @param item: enum settingsP25Items.
 * @param step: +1 or -1.
 */
static void _ui_changeP25Setting(uint8_t item, int step)
{
    switch (item) {
        case P25_S_NAC:
            state.settings.p25Nac =
                (uint16_t)((state.settings.p25Nac + 4097 + step) % 4097);
            if (state.channel.mode == OPMODE_P25)
                state.channel.p25.rxNac = 0;
            break;
        case P25_S_FOLLOW:
            state.settings.p25NoFollow = !state.settings.p25NoFollow;
            break;
        case P25_S_ENC:
            state.settings.p25ShowEnc = !state.settings.p25ShowEnc;
            break;
#ifdef CONFIG_P25_TX
        case P25_S_TX_NAC: {
            uint16_t nac = p25Tx_nac(state.settings.p25TxNac);
            state.settings.p25TxNac =
                (uint16_t)(((nac + 4096 + step) % 4096) + 1);
            return;
        }
        case P25_S_TX_TG: {
            uint16_t tg = p25Tx_talkgroup(state.settings.p25TxTg);
            if (step < 0 && tg <= 1)
                state.settings.p25TxTg = 65535u;
            else if (step > 0 && tg >= 65535u)
                state.settings.p25TxTg = 1u;
            else
                state.settings.p25TxTg = (uint16_t)(tg + step);
            return;
        }
        case P25_S_TX_ID: {
            uint32_t id = p25Tx_radioId(state.settings.p25TxId,
                                        state.settings.dmrTxId);
            if (step < 0 && id <= 1)
                state.settings.p25TxId = 16777215u;
            else if (step > 0 && id >= 16777215u)
                state.settings.p25TxId = 1u;
            else
                state.settings.p25TxId = id + step;
            return;
        }
        case P25_S_POWER:
            _ui_changeFmSetting(FM_POWER, step);
            return;
#endif
        default:
            return;
    }
    _ui_p25ApplySettings();
}

/**
 * P25 keys on the main screens (called before KEY_ESC in VFO and MEM):
 * - RED (ESC): skip active call / return to CC; when idle, normal VFO/MEM.
 * - #: toggle talkgroup hold on current/last group call.
 * - *: toggle NAC lock between Any and currently decoded NAC.
 * - 0: open recent P25 calls screen.
 *
 * @return true if the key was consumed.
 */
static bool _ui_p25Keys(kbd_msg_t msg)
{
    if ((state.channel.mode != OPMODE_P25) || msg.long_press)
        return false;

    if (msg.keys & KEY_ESC) {
        if (p25Status_stopCall(getTick())) {
            p25Speech_drop();
            return true;
        }
        return false;
    }
    if (msg.keys & KEY_HASH) {
        if (p25Status_heldTg() != 0) {
            p25Status_holdTg(0);
        } else {
            struct p25Status ps;
            p25_getStatus(&ps);
            uint16_t tg = 0;
            const struct p25StatusCall *sc = p25_shownCall(&ps, getTick());
            if (sc != NULL && sc->call.group && sc->call.tgid != 0)
                tg = sc->call.tgid;
            else if (ps.nRecent > 0 && ps.recent[0].call.group
                     && ps.recent[0].call.tgid != 0)
                tg = ps.recent[0].call.tgid;
            if (tg != 0)
                p25Status_holdTg(tg);
        }
        return true;
    }
    if (msg.keys & KEY_STAR) {
        struct p25Status ps;
        p25_getStatus(&ps);
        uint16_t cur = (state.channel.p25.rxNac != 0)
                           ? state.channel.p25.rxNac
                           : state.settings.p25Nac;
        state.channel.p25.rxNac = 0;
        if (cur != 0)
            state.settings.p25Nac = 0;
        else if (ps.nacKnown)
            state.settings.p25Nac = (uint16_t)((ps.nac & 0x0FFFu) + 1u);
        _ui_p25ApplySettings();
        return true;
    }
    if (msg.keys & KEY_0) {
        ui_state.last_main_state = state.ui_screen;
        ui_state.menu_selected = 0;
        state.ui_screen = P25_RECENT;
        return true;
    }
    return false;
}
#endif

#ifdef CONFIG_YSF
/* In ui_modes.c and ui_menu.c */
extern void _ui_drawYsfRecent(ui_state_t *ui_state);
extern void _ui_drawSettingsYsf(ui_state_t *ui_state);

/**
 * Push the effective YSF DG-ID filter to YsfStatus.
 * Uses the channel's rxDgId when set, otherwise settings.ysfDgId.
 */
static void _ui_ysfApplySettings(void)
{
    struct ysfFilter f;
    uint8_t dgId = (state.channel.mode == OPMODE_YSF
                    && state.channel.ysf.rxDgId != 0)
                       ? state.channel.ysf.rxDgId
                       : state.settings.ysfDgId;
    f.dgIdFilter = (dgId <= 99u) ? dgId : 0u;
    ysf_setFilter(&f);
}

/**
 * Change a YSF setting.
 *
 * @param item: enum settingsYsfItems.
 * @param step: +1 or -1.
 */
static void _ui_changeYsfSetting(uint8_t item, int step)
{
    switch (item) {
        case S_YSF_DGID:
            state.settings.ysfDgId =
                (uint8_t)((state.settings.ysfDgId + 100 + step) % 100);
            if (state.channel.mode == OPMODE_YSF)
                state.channel.ysf.rxDgId = 0;
            break;
#ifdef CONFIG_YSF_TX
        case S_YSF_TX_DGID:
            state.settings.ysfTxDgId =
                (uint8_t)((ysfTx_dgId(state.settings.ysfTxDgId) + 100 + step)
                          % 100);
            return;
        case S_YSF_POWER:
            _ui_changeFmSetting(FM_POWER, step);
            return;
#endif
        default:
            return;
    }
    _ui_ysfApplySettings();
}

/**
 * YSF keys on the main screens (called before KEY_ESC in VFO and MEM):
 * - RED (ESC): skip active/hanging call; when idle, normal VFO/MEM switch.
 * - *: toggle DG-ID lock between Any (00) and current/last heard DG-ID.
 * - 0: open recent YSF calls screen.
 *
 * @return true if the key was consumed.
 */
static bool _ui_ysfKeys(kbd_msg_t msg)
{
    if ((state.channel.mode != OPMODE_YSF) || msg.long_press)
        return false;

    if (msg.keys & KEY_ESC) {
        if (ysf_statusActive()) {
            ysf_statusCallEnd(getTick(), true);
            ysfSpeech_drop();
            return true;
        }
        return false;
    }
    if (msg.keys & KEY_STAR) {
#ifdef CONFIG_YSF_SECTION
        static struct ysfStatus ys __attribute__((section(CONFIG_YSF_SECTION)));
#else
        static struct ysfStatus ys;
#endif
        ysf_getStatus(&ys);
        uint8_t cur = (state.channel.ysf.rxDgId != 0)
                          ? state.channel.ysf.rxDgId
                          : state.settings.ysfDgId;
        state.channel.ysf.rxDgId = 0;
        if (cur != 0) {
            state.settings.ysfDgId = 0;
        } else {
            const struct ysfStatusCall *sc = ysf_shownCall(&ys, getTick());
            uint8_t heard = 0;
            if (sc != NULL && sc->call.dgId > 0u && sc->call.dgId <= 99u)
                heard = sc->call.dgId;
            else if (ys.lastDgId > 0u && ys.lastDgId <= 99u)
                heard = ys.lastDgId;
            else if (ys.nRecent > 0u && ys.recent[0].call.dgId > 0u
                     && ys.recent[0].call.dgId <= 99u)
                heard = ys.recent[0].call.dgId;
            if (heard != 0)
                state.settings.ysfDgId = heard;
        }
        _ui_ysfApplySettings();
        return true;
    }
    if (msg.keys & KEY_0) {
        ui_state.last_main_state = state.ui_screen;
        ui_state.menu_selected = 0;
        state.ui_screen = YSF_RECENT;
        return true;
    }
    return false;
}
#endif

#ifdef CONFIG_DSTAR
/* In ui_modes.c and ui_menu.c */
extern void _ui_drawDstarRecent(ui_state_t *ui_state);
extern void _ui_drawSettingsDstar(ui_state_t *ui_state);

#ifdef CONFIG_DSTAR_TX
static void _ui_changeFmSetting(uint8_t item, int step);

static void _ui_changeDstarSetting(uint8_t item, int step)
{
    switch (item) {
        case S_DSTAR_POWER:
            _ui_changeFmSetting(FM_POWER, step);
            return;
        default:
            return;
    }
}
#endif

/**
 * D-STAR keys on the main screens:
 * - RED (ESC): skip active call; when idle, normal VFO/MEM switch.
 * - 0: open recent D-STAR calls screen.
 */
static bool _ui_dstarKeys(kbd_msg_t msg)
{
    if ((state.channel.mode != OPMODE_DSTAR) || msg.long_press)
        return false;

    if (msg.keys & KEY_ESC) {
        if (dstarStatus_active()) {
            dstarStatus_requestSkip();
            dstarSpeech_drop();
            return true;
        }
        return false;
    }
    if (msg.keys & KEY_0) {
        ui_state.last_main_state = state.ui_screen;
        ui_state.menu_selected = 0;
        state.ui_screen = DSTAR_RECENT;
        return true;
    }
    return false;
}
#endif

int _ui_handleToneSelectScroll(bool direction_up);

#ifdef CONFIG_SELFTEST
static void _ui_menuBack(uint8_t prev_state);

/** Open the self test on the parts page, running the checks */
static void _ui_selfTestOpen(void)
{
    ui_state.selftest_page = SELFTEST_PAGE_PARTS;
    ui_state.selftest_scroll = 0;
    ui_state.selftest_keys_seen = 0;
    ui_state.selftest_keys_last = 0;
    ui_state.selftest_keys_long = false;
    ui_state.selftest_count = (uint8_t)selftest_run(ui_state.selftest_items,
                                                    SELFTEST_ITEMS);
    state.ui_screen = SELF_TEST;
}

/** Go to a page of the self test */
static void _ui_selfTestPage(uint8_t page)
{
    // The microphone level is measured only while it is captured
    audio_setMicMonitor(page == SELFTEST_PAGE_LIVE);
    ui_state.selftest_page = page;
    ui_state.selftest_scroll = 0;
}

/**
 * Keys of the self test. Long red leaves, long * and # change page from
 * any page. On the keys page every other key is only shown. On the others
 * short red leaves too, * and # change page, up and down scroll, and green
 * runs the checks again.
 */
/* Red twice within this long leaves the keys page of the self test */
#define SELFTEST_RED_TWICE_MS 1500

static void _ui_selfTestKey(kbd_msg_t msg)
{
    uint8_t page = ui_state.selftest_page;

    if(msg.keys == 0)
        return;

    if(page == SELFTEST_PAGE_KEYS)
    {
        ui_state.selftest_keys_seen |= msg.keys;
        ui_state.selftest_keys_last = msg.keys;
        ui_state.selftest_keys_long = msg.long_press;
    }

    bool keysPage = page == SELFTEST_PAGE_KEYS;
    bool pageKey = msg.long_press || !keysPage;

    // On the keys page red twice in a row also leaves: the first press is
    // tested as any key, the second soon after leaves
    static long long lastRed;
    if(keysPage && (msg.keys == KEY_ESC) && !msg.long_press)
    {
        long long now = getTick();
        if((lastRed != 0) && (now - lastRed) <= SELFTEST_RED_TWICE_MS)
            pageKey = true;
        lastRed = now;
    }
    else if(keysPage && (msg.keys != 0))
        lastRed = 0;

    if((msg.keys & KEY_ESC) && pageKey)
    {
        _ui_selfTestPage(SELFTEST_PAGE_PARTS);
        audio_setMicMonitor(false);
        _ui_menuBack(MENU_TOP);
    }
    else if((msg.keys & KEY_HASH) && pageKey)
        _ui_selfTestPage((page + 1) % SELFTEST_PAGES);
    else if((msg.keys & KEY_STAR) && pageKey)
        _ui_selfTestPage((page + SELFTEST_PAGES - 1) % SELFTEST_PAGES);
    else if(keysPage || msg.long_press)
        return;
    else if(msg.keys & (KEY_UP | KNOB_LEFT))
    {
        if(ui_state.selftest_scroll > 0)
            ui_state.selftest_scroll--;
    }
    else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
        ui_state.selftest_scroll++;
    else if((msg.keys & KEY_ENTER) && page == SELFTEST_PAGE_PARTS)
        ui_state.selftest_count =
            (uint8_t)selftest_run(ui_state.selftest_items, SELFTEST_ITEMS);
}
#endif

/* Tone picker: digits typed to jump are forgotten after this long */
#define TONE_PICK_DIGITS_MS 2000

/**
 * Green on TX tone or RX tone in Settings > FM: the kinds of tone, on the
 * one in use.
 */
static void _ui_tonePickOpen(bool tx)
{
    const channel_t *ch = &state.channel;

    ui_state.tone_pick_tx = tx;
    ui_state.tone_pick_pos = tx ? _ui_tonePickPos(ch->fm.txToneEn,
                                                  ch->fm.txTone, ch->txDcs,
                                                  ch->txDcsInv)
                                : _ui_tonePickPos(ch->fm.rxToneEn,
                                                  ch->fm.rxTone, ch->rxDcs,
                                                  ch->rxDcsInv);
    ui_state.tone_pick_kind = _ui_tonePickKind(ui_state.tone_pick_pos);
    ui_state.tone_pick_list = false;
    ui_state.tone_pick_digits[0] = '\0';
    state.ui_screen = TONE_PICK;
}

/** The choice selected becomes the channel's TX or RX tone */
static void _ui_tonePickApply(void)
{
    bool en, dcs, inv;
    uint8_t idx;

    _ui_tonePickGet(ui_state.tone_pick_pos, &en, &idx, &dcs, &inv);
    if(ui_state.tone_pick_tx)
    {
        state.channel.fm.txToneEn = en;
        if(en)
        {
            state.channel.fm.txTone = idx;
            state.channel.txDcs = dcs;
            state.channel.txDcsInv = inv;
        }
    }
    else
    {
        state.channel.fm.rxToneEn = en;
        if(en)
        {
            state.channel.fm.rxTone = idx;
            state.channel.rxDcs = dcs;
            state.channel.rxDcsInv = inv;
        }
    }
}

/** Open the list of a kind, on the choice in it if it has it */
static void _ui_tonePickList(uint8_t kind)
{
    ui_state.tone_pick_kind = kind;
    ui_state.tone_pick_list = true;
    ui_state.tone_pick_digits[0] = '\0';
    if(_ui_tonePickKind(ui_state.tone_pick_pos) != kind)
        ui_state.tone_pick_pos = _ui_tonePickStart(kind);
}

/**
 * Keys of the tone picker. On the kinds: up and down, green opens the kind's
 * list (Off is used at once), 1 to 3 open CTCSS, DCS and DCS inverted
 * straight away. In a list: up and down move one, * and # to the list of the
 * kind before or after, numbers jump to the tone or code starting with them
 * (885 for 88.5, 023 for D023), green picks, red back to the kinds.
 */
static void _ui_tonePickKey(kbd_msg_t msg, bool *sync_rtx)
{
    uint8_t kinds = _ui_tonePickKinds();
    uint8_t kind = ui_state.tone_pick_kind;
    long long now = getTick();

    if((msg.keys == 0) || msg.long_press)
        return;

    if(!ui_state.tone_pick_list)
    {
        if(input_isNumberPressed(msg))
        {
            uint8_t k = input_getPressedNumber(msg);
            if((k > TP_KIND_OFF) && (k < kinds))
                _ui_tonePickList(k);
        }
        else if(msg.keys & (KEY_UP | KNOB_LEFT))
            ui_state.tone_pick_kind = (kind + kinds - 1) % kinds;
        else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
            ui_state.tone_pick_kind = (kind + 1) % kinds;
        else if(msg.keys & KEY_ENTER)
        {
            if(kind != TP_KIND_OFF)
            {
                _ui_tonePickList(kind);
                return;
            }
            ui_state.tone_pick_pos = 0;
            _ui_tonePickApply();
            *sync_rtx = true;
            state.ui_screen = SETTINGS_FM;
        }
        else if(msg.keys & KEY_ESC)
            state.ui_screen = SETTINGS_FM;
        return;
    }

    uint16_t start = _ui_tonePickStart(kind);
    uint16_t count = _ui_tonePickEnd(kind) - start;
    uint16_t i = ui_state.tone_pick_pos - start;

    if(input_isNumberPressed(msg))
    {
        size_t n = strlen(ui_state.tone_pick_digits);
        if((now - ui_state.tone_pick_tick > TONE_PICK_DIGITS_MS)
           || (n + 1 >= sizeof(ui_state.tone_pick_digits)))
            n = 0;
        ui_state.tone_pick_digits[n] = '0' + input_getPressedNumber(msg);
        ui_state.tone_pick_digits[n + 1] = '\0';
        ui_state.tone_pick_tick = now;
        int found = _ui_tonePickFind(kind, ui_state.tone_pick_digits);
        if(found >= 0)
            ui_state.tone_pick_pos = (uint16_t)found;
        return;
    }

    ui_state.tone_pick_digits[0] = '\0';

    if(msg.keys & (KEY_UP | KNOB_LEFT))
        ui_state.tone_pick_pos = start + (i + count - 1) % count;
    else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
        ui_state.tone_pick_pos = start + (i + 1) % count;
    else if(msg.keys & (KEY_STAR | KEY_HASH))
    {
        // The kind before or after, not Off
        uint8_t lists = kinds - 1;
        uint8_t k = kind - 1;
        k = (msg.keys & KEY_STAR) ? (k + lists - 1) % lists
                                  : (k + 1) % lists;
        _ui_tonePickList(k + 1);
    }
    else if(msg.keys & KEY_ENTER)
    {
        _ui_tonePickApply();
        *sync_rtx = true;
        state.ui_screen = SETTINGS_FM;
    }
    else if(msg.keys & KEY_ESC)
    {
        ui_state.tone_pick_list = false;
        ui_state.tone_pick_digits[0] = '\0';
    }
}

/**
 * Change an FM setting (Settings > FM). Width, power and tones are the
 * current channel's, as with the side key shortcuts.
 *
 * @param item: enum settingsFMItems.
 * @param step: +1 or -1.
 */
/**
 * Change a setting of Settings > Radio that steps (not the offset).
 *
 * @param item: enum settingsRadioItems.
 * @param step: +1 or -1.
 */
static void _ui_changeRadioSetting(uint8_t item, int step)
{
    switch (item) {
#ifdef CONFIG_ROGER_BEEP
        case R_TALK_PERMIT:
            state.settings.talkPermit =
                (uint8_t)((state.settings.talkPermit + TALK_PERMIT_STYLES + step)
                          % TALK_PERMIT_STYLES);
            break;
        case R_ROGER_BEEP:
            state.settings.rogerBeep =
                (uint8_t)((state.settings.rogerBeep + ROGER_BEEP_STYLES + step)
                          % ROGER_BEEP_STYLES);
            break;
#endif
#ifdef CONFIG_VOX
        case R_VOX:
            state.settings.voxLevel =
                (uint8_t)((state.settings.voxLevel + VOX_LEVELS + 1 + step)
                          % (VOX_LEVELS + 1));
            break;
        case R_VOX_DELAY:
            state.settings.voxDelay =
                (uint8_t)((state.settings.voxDelay + VOX_DELAYS + step)
                          % VOX_DELAYS);
            break;
#endif
#ifdef CONFIG_SCAN
        case R_SCAN_RESUME:
            state.settings.scanResume =
                (uint8_t)((state.settings.scanResume + SCAN_RESUME_NUM + step)
                          % SCAN_RESUME_NUM);
            break;
        case R_SCAN_MODES:
            state.settings.scanAllModes = !state.settings.scanAllModes;
            break;
#endif
        default:
            (void)step;
            break;
    }
}

static void _ui_changeFmSetting(uint8_t item, int step)
{
    static const uint32_t powers[] = { 1000, 2500, 5000 };
    enum vpQueueFlags queueFlags = vp_getVoiceLevelQueueFlags();
    size_t i;

    switch(item)
    {
        case FM_SQUELCH:
            if((step < 0) && (state.settings.sqlLevel > 0))
                state.settings.sqlLevel--;
            else if((step > 0) && (state.settings.sqlLevel < 15))
                state.settings.sqlLevel++;
            vp_announceSquelch(state.settings.sqlLevel, queueFlags);
            break;

        case FM_WIDTH:
            state.channel.bandwidth = (state.channel.bandwidth == BW_12_5)
                                    ? BW_25 : BW_12_5;
            vp_announceBandwidth(state.channel.bandwidth, queueFlags);
            break;

        case FM_POWER:
            // Nearest level, then the next one up or down
            for(i = 0; i < 2 && state.channel.power > powers[i]; i++)
                ;
            if((step > 0) && (i < 2))
                i++;
            else if((step < 0) && (i > 0))
                i--;
            state.channel.power = powers[i];
            vp_announcePower(state.channel.power, queueFlags);
            break;

        case FM_TONE_MODE:
            _ui_handleToneSelectScroll(step > 0);
            vp_announceCTCSS(state.channel.fm.rxToneEn,
                             state.channel.fm.rxTone,
                             state.channel.fm.txToneEn,
                             state.channel.fm.txTone,
                             queueFlags | vpqIncludeDescriptions);
            break;

        case FM_TX_TONE: {
            uint8_t idx = state.channel.fm.txTone;
            bool dcs = state.channel.txDcs, inv = state.channel.txDcsInv;
            _ui_stepTone(&idx, &dcs, &inv, step);
            state.channel.fm.txTone = idx;
            state.channel.txDcs = dcs;
            state.channel.txDcsInv = inv;
            vp_announceCTCSS(state.channel.fm.rxToneEn,
                             state.channel.fm.rxTone,
                             state.channel.fm.txToneEn,
                             state.channel.fm.txTone, queueFlags);
            break;
        }

#ifdef CONFIG_DTMF
        case FM_TX_HASH:
            state.settings.txHash1750 = !state.settings.txHash1750;
            break;
#endif
#ifdef CONFIG_TETRA_CALLREC
        case FM_SAVE_CALLS:
            _ui_toggleSaveMode(OPMODE_FM);
            break;
#endif


        case FM_RX_TONE: {
            uint8_t idx = state.channel.fm.rxTone;
            bool dcs = state.channel.rxDcs, inv = state.channel.rxDcsInv;
            _ui_stepTone(&idx, &dcs, &inv, step);
            state.channel.fm.rxTone = idx;
            state.channel.rxDcs = dcs;
            state.channel.rxDcsInv = inv;
            vp_announceCTCSS(state.channel.fm.rxToneEn,
                             state.channel.fm.rxTone,
                             state.channel.fm.txToneEn,
                             state.channel.fm.txTone, queueFlags);
            break;
        }

        default:
            break;
    }
}

#ifdef CONFIG_FAST_COPY
/* In ui_modes.c */
extern void _ui_drawFastCopy(ui_state_t *ui_state);

/**
 * Long * in FM, on the main screens: fast copy, reading the frequency and
 * tone of a radio transmitting next to this one.
 *
 * @return true if the key was used.
 */
static bool _ui_fastCopyKey(kbd_msg_t msg)
{
    if((state.channel.mode != OPMODE_FM) || !msg.long_press
       || (msg.keys != KEY_STAR))
        return false;

    ui_state.last_main_state = state.ui_screen;
    fastCopy_start();
    state.ui_screen = FAST_COPY;
    return true;
}

/**
 * Copy what fast copy found into the VFO, and go to VFO mode.
 */
static void _ui_fastCopyApply(bool *sync_rtx)
{
    struct fastCopyResult r;
    fastCopy_get(&r);
    if(r.state != FAST_COPY_FOUND)
        return;

    // From memory mode: the VFO, which then takes the copy
    if(ui_state.last_main_state == MAIN_MEM)
        state.channel = state.vfo_channel;

    freq_t hz = fastCopy_channel(r.hz);
    state.channel.mode = OPMODE_FM;
    state.channel.rx_frequency = hz;
    state.channel.tx_frequency = hz;
    state.channel.fm.rxToneEn = r.toneFound;
    state.channel.fm.txToneEn = r.toneFound;
    if(r.toneFound)
    {
        uint8_t idx = 0;
        bool dcs = (r.tone & RTX_TONE_DCS) != 0;
        if(dcs)
        {
            for(uint8_t i = 0; i < DCS_CODE_NUM; i++)
            {
                if(dcs_code[i] == (r.tone & 0x1ff))
                    idx = i;
            }
        }
        else
        {
            // The nearest CTCSS tone
            uint16_t best = 0xffff;
            for(uint8_t i = 0; i < CTCSS_FREQ_NUM; i++)
            {
                uint16_t d = (ctcss_tone[i] > r.tone) ? ctcss_tone[i] - r.tone
                                                      : r.tone - ctcss_tone[i];
                if(d < best)
                {
                    best = d;
                    idx = i;
                }
            }
        }
        bool inv = (r.tone & RTX_TONE_DCS_INV) != 0;
        state.channel.fm.rxTone = idx;
        state.channel.fm.txTone = idx;
        state.channel.rxDcs = dcs;
        state.channel.txDcs = dcs;
        state.channel.rxDcsInv = dcs && inv;
        state.channel.txDcsInv = dcs && inv;
    }
    state.vfo_channel = state.channel;
    state.ui_screen = MAIN_VFO;
    state.txDisable = false;
    *sync_rtx = true;
}
#endif

#ifdef CONFIG_SCAN
/*
 * Scan, from a long 0: memory mode goes through the memory channels of the
 * mode in use (FM, M17, DMR or NXDN), or of all four (Settings > FM > Scan),
 * VFO mode steps the FM frequency through its band. It hops on each status
 * update (100 ms) while nothing is heard, and stops on a call: the squelch
 * open in FM, a call decoded in the digital modes. A digital channel with
 * no carrier is left at once; with one, the scan waits a little for a call.
 * T mode is left out: its control channel always transmits.
 */

/* After a hop, before the signal there counts: the rtx thread retunes and
 * the RSSI filter settles */
#define SCAN_SETTLE_MS 90
/* After a hop to another mode: the mode starts (audio, receiver) */
#define SCAN_SWITCH_SETTLE_MS 300
/* A carrier on a digital channel: how long to wait for a call there. DMR
 * names a call from its header, else from a voice superframe (360 ms) */
#define SCAN_DMR_MS 900
#define SCAN_DIGITAL_MS 600
/* A carrier for the digital modes with the squelch off */
#define SCAN_CARRIER_DBM (-120)
/* A carrier on a channel with a receive tone: how long to wait for the
 * tone before going on */
#define SCAN_TONE_MS 600
/* Status updates in a row with the squelch open before stopping */
#define SCAN_OPENS 2
/* Carrier resume: going on once nothing is heard for this long */
#define SCAN_CARRIER_MS 2000
/* Time resume: going on this long after stopping */
#define SCAN_TIME_MS 5000

/**
 * @return the number of memory channels, in the bank if one is in use.
 */
static uint16_t _ui_scanChannelCount(void)
{
    if(state.bank_enabled)
    {
        bankHdr_t bank = { 0 };
        cps_readBankHeader(&bank, state.bank);
        return bank.ch_count;
    }

    channel_t ch;
    uint16_t n = 0;
    while((n < 4096) && (cps_readChannel(&ch, n) != -1))
        n++;
    return n;
}

/* Inside CONFIG_SCAN: it counts the channels with _ui_scanChannelCount() */
#ifdef CONFIG_UI_FM_SCREEN
#define UI_MEMORY_BY_MODE
#endif

#ifdef UI_MEMORY_BY_MODE
/**
 * Read a memory channel by its index in memory mode (in the bank, if one is
 * active), without selecting it.
 *
 * @return -1 if there is no such channel.
 */
static int _ui_readMemoryChannel(int32_t idx, channel_t *ch)
{
    if(state.bank_enabled)
    {
        bankHdr_t bank = { 0 };
        cps_readBankHeader(&bank, state.bank);
        if((idx < 0) || (idx >= bank.ch_count))
            return -1;
        idx = cps_readBankData(state.bank, idx);
    }

    return cps_readChannel(ch, idx);
}

/**
 * The first memory channel of a mode from one on, in a direction, wrapping
 * around: memory mode keeps to the channels of the mode it is in, FM or T
 * mode.
 *
 * @param from: index to look at first.
 * @param dir: +1 or -1.
 * @param mode: the mode.
 * @return its index, or -1 if no channel has that mode.
 */
static int32_t _ui_memoryChannelOfMode(int32_t from, int dir, uint8_t mode)
{
    uint16_t count = _ui_scanChannelCount();
    channel_t ch;

    for(uint16_t tries = 0; tries < count; tries++)
    {
        int32_t idx = ((from + dir * (int32_t)tries) % count + count) % count;
        if((_ui_readMemoryChannel(idx, &ch) != -1) && (ch.mode == mode))
            return idx;
    }

    return -1;
}

/* Last memory channel used in each mode, -1 for none yet */
static int16_t memoryIndexOfMode[OPMODE_DSTAR + 1] = {
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1
};

/* Last VFO of each mode: red keeps to the mode it is in, both ways */
static channel_t vfoOfMode[OPMODE_DSTAR + 1];
static bool vfoOfModeSet[OPMODE_DSTAR + 1];

/**
 * The VFO to go back to from memory mode: the last one of the memory
 * channel's mode, else one on the memory channel's frequency in that mode.
 */
static void _ui_fsm_vfoOfMode(void)
{
    uint8_t mode = state.channel.mode;
    if((mode > OPMODE_DSTAR) || (state.vfo_channel.mode == mode))
        return;

    if(vfoOfModeSet[mode])
    {
        state.vfo_channel = vfoOfMode[mode];
        return;
    }

    state.vfo_channel = state.channel;
    state.vfo_channel.name[0] = '\0';
#ifdef CONFIG_P25
    state.vfo_channel.rx_only =
        (state.vfo_channel.mode == OPMODE_P25
         && (state.vfo_channel.p25.flags & CHLIST_P25_CH_SITE) != 0)
            ? 1
            : 0;
#else
    state.vfo_channel.rx_only = 0;
#endif
}

/**
 * Memory mode from the VFO: on the last channel used in the VFO's mode, or
 * the first one of that mode. Without a channel of that mode the VFO stays:
 * the last channel used would be of another mode (an M17 VFO went to the
 * DMR channel at the top of the list).
 *
 * @return as _ui_fsm_loadChannel(), -1 with no channel of the mode.
 */
static int _ui_fsm_enterMemory(bool *sync_rtx)
{
    uint8_t mode = state.channel.mode;
    int32_t from = state.channel_index;
    if((mode <= OPMODE_DSTAR) && (memoryIndexOfMode[mode] >= 0))
        from = memoryIndexOfMode[mode];

    int32_t idx = _ui_memoryChannelOfMode(from, 1, mode);
    if(idx < 0)
        return -1;

    return _ui_fsm_loadChannel((int16_t)idx, sync_rtx);
}

/**
 * A mode change on the main screens goes to the new mode's own place, not
 * the frequency in use (GMRS 1 in T mode, a TETRA carrier in FM): in memory
 * mode its last channel, or its first; in VFO mode its last VFO, or the
 * frequency of its first channel.
 *
 * @return false if the mode has no place of its own (M17, or no channel
 * of that mode): the frequency in use is kept.
 */
static bool _ui_fsm_toModePlace(uint8_t from, uint8_t to, bool *sync_rtx)
{
    if((from > OPMODE_DSTAR) || (to > OPMODE_DSTAR))
        return false;

    if(state.ui_screen == MAIN_MEM)
    {
        memoryIndexOfMode[from] = state.channel_index;
        int32_t start = (memoryIndexOfMode[to] >= 0) ? memoryIndexOfMode[to]
                                                     : 0;
        int32_t idx = _ui_memoryChannelOfMode(start, 1, to);
        if(idx < 0)
        {
#ifdef CONFIG_P25
            if(to == OPMODE_P25)
            {
                /* Zero-programming VFO mode when no P25 channels exist */
                if(vfoOfModeSet[to])
                {
                    state.channel = vfoOfMode[to];
                }
                else
                {
                    state.channel.mode = OPMODE_P25;
                    state.channel.bandwidth = BW_12_5;
                    state.channel.rx_only = 0;
                    state.channel.name[0] = '\0';
                    state.channel.tx_frequency = state.channel.rx_frequency;
                    state.channel.p25.rxNac = 0;
                    state.channel.p25.flags = 0;
                    state.channel.p25.siteIdx = 0xFF;
                }
                state.vfo_channel = state.channel;
                state.ui_screen = MAIN_VFO;
                _ui_p25ApplySettings();
                *sync_rtx = true;
                return true;
            }
#endif
#ifdef CONFIG_YSF
            if(to == OPMODE_YSF)
            {
                /* Zero-programming VFO mode when no YSF channels exist */
                if(vfoOfModeSet[to])
                {
                    state.channel = vfoOfMode[to];
                }
                else
                {
                    state.channel.mode = OPMODE_YSF;
                    state.channel.bandwidth = BW_12_5;
                    state.channel.rx_only = 0;
                    state.channel.name[0] = '\0';
                    state.channel.tx_frequency = state.channel.rx_frequency;
                    memset(&state.channel.ysf, 0, sizeof(state.channel.ysf));
                }
                state.vfo_channel = state.channel;
                state.ui_screen = MAIN_VFO;
                _ui_ysfApplySettings();
                *sync_rtx = true;
                return true;
            }
#endif
#ifdef CONFIG_DSTAR
            if(to == OPMODE_DSTAR)
            {
                /* Zero-programming VFO mode when no D-STAR channels exist */
                if(vfoOfModeSet[to])
                {
                    state.channel = vfoOfMode[to];
                }
                else
                {
                    state.channel.mode = OPMODE_DSTAR;
                    state.channel.bandwidth = BW_12_5;
#ifdef CONFIG_DSTAR_TX
                    state.channel.rx_only = 0;
#else
                    state.channel.rx_only = 1;
#endif
                    state.channel.name[0] = '\0';
                    state.channel.tx_frequency = state.channel.rx_frequency;
                    memset(&state.channel.dstar, 0, sizeof(state.channel.dstar));
                }
                state.vfo_channel = state.channel;
                state.ui_screen = MAIN_VFO;
                *sync_rtx = true;
                return true;
            }
#endif
            return false;
        }
        return _ui_fsm_loadChannel((int16_t)idx, sync_rtx) != -1;
    }

    vfoOfMode[from] = state.channel;
    vfoOfModeSet[from] = true;
    if(vfoOfModeSet[to])
    {
        state.channel = vfoOfMode[to];
    }
    else
    {
        channel_t ch;
        int32_t idx = _ui_memoryChannelOfMode(0, 1, to);
        if((idx < 0) || (_ui_readMemoryChannel(idx, &ch) == -1))
        {
#ifdef CONFIG_P25
            if(to == OPMODE_P25)
            {
                /* Stay in MAIN_VFO with zero-programming P25 defaults */
                state.channel.mode = OPMODE_P25;
                state.channel.bandwidth = BW_12_5;
                state.channel.rx_only = 0;
                state.channel.name[0] = '\0';
                state.channel.tx_frequency = state.channel.rx_frequency;
                state.channel.p25.rxNac = 0;
                state.channel.p25.flags = 0;
                state.channel.p25.siteIdx = 0xFF;
                state.vfo_channel = state.channel;
                _ui_p25ApplySettings();
                *sync_rtx = true;
                return true;
            }
#endif
#ifdef CONFIG_YSF
            if(to == OPMODE_YSF)
            {
                /* Stay in MAIN_VFO with zero-programming YSF defaults */
                state.channel.mode = OPMODE_YSF;
                state.channel.bandwidth = BW_12_5;
                state.channel.rx_only = 0;
                state.channel.name[0] = '\0';
                state.channel.tx_frequency = state.channel.rx_frequency;
                memset(&state.channel.ysf, 0, sizeof(state.channel.ysf));
                state.vfo_channel = state.channel;
                _ui_ysfApplySettings();
                *sync_rtx = true;
                return true;
            }
#endif
#ifdef CONFIG_DSTAR
            if(to == OPMODE_DSTAR)
            {
                /* Stay in MAIN_VFO with zero-programming D-STAR defaults */
                state.channel.mode = OPMODE_DSTAR;
                state.channel.bandwidth = BW_12_5;
#ifdef CONFIG_DSTAR_TX
                state.channel.rx_only = 0;
#else
                state.channel.rx_only = 1;
#endif
                state.channel.name[0] = '\0';
                state.channel.tx_frequency = state.channel.rx_frequency;
                memset(&state.channel.dstar, 0, sizeof(state.channel.dstar));
                state.vfo_channel = state.channel;
                *sync_rtx = true;
                return true;
            }
#endif
            return false;
        }
        state.channel = ch;
        state.channel.name[0] = '\0';
#ifdef CONFIG_P25
        state.channel.rx_only =
            (state.channel.mode == OPMODE_P25
             && (state.channel.p25.flags & CHLIST_P25_CH_SITE) != 0)
                ? 1
                : 0;
#else
        state.channel.rx_only = 0;
#endif
    }
    state.vfo_channel = state.channel;
#ifdef CONFIG_P25
    if(state.channel.mode == OPMODE_P25)
        _ui_p25ApplySettings();
#endif
#ifdef CONFIG_YSF
    if(state.channel.mode == OPMODE_YSF)
        _ui_ysfApplySettings();
#endif
    *sync_rtx = true;
    return true;
}

/**
 * At power on: the frequency kept from the last power off, if it is a
 * channel of another mode (T mode on GMRS 1, FM on a TETRA carrier, as kept
 * by firmware before modes had places of their own), is replaced by the
 * first channel of the mode in use.
 */
static void _ui_checkStartChannel(void)
{
    uint8_t mode = state.channel.mode;
    if((mode != OPMODE_FM) && (mode != OPMODE_TETRA))
        return;

    uint16_t count = _ui_scanChannelCount();
    bool own = false, other = false;
    channel_t ch;
    for(uint16_t i = 0; i < count; i++)
    {
        if(_ui_readMemoryChannel(i, &ch) == -1)
            break;
        if(ch.rx_frequency != state.channel.rx_frequency)
            continue;
        if(ch.mode == mode)
            own = true;
        else
            other = true;
    }
    if(!other || own)
        return;

    int32_t idx = _ui_memoryChannelOfMode(0, 1, mode);
    if((idx < 0) || (_ui_readMemoryChannel(idx, &ch) == -1))
        return;
    state.channel = ch;
    state.channel.name[0] = '\0';
    state.channel.rx_only = 0;
    state.vfo_channel = state.channel;
}

/**
 * Up or down in memory mode: the next channel of the same mode.
 *
 * @param dir: +1 or -1.
 */
static void _ui_fsm_stepMemory(int dir, bool *sync_rtx)
{
    int32_t idx = _ui_memoryChannelOfMode(state.channel_index + dir, dir,
                                          state.channel.mode);
    if(idx < 0)
        idx = state.channel_index + dir;
    _ui_fsm_loadChannel((int16_t)idx, sync_rtx);
}
#endif /* UI_MEMORY_BY_MODE */

/** @return true for a mode whose channels the scan goes through */
static bool _ui_scanModeOk(uint8_t mode)
{
    if(state.ui_screen != MAIN_MEM)
        return mode == OPMODE_FM;
    if(!state.settings.scanAllModes)
        return mode == ui_state.scan_mode;
    switch(mode)
    {
        case OPMODE_FM:
        #ifdef CONFIG_M17
        case OPMODE_M17:
        #endif
        #ifdef CONFIG_DMR_RX
        case OPMODE_DMR:
        #endif
        #ifdef CONFIG_NXDN_RX
        case OPMODE_NXDN:
        #endif
        #ifdef CONFIG_P25
        case OPMODE_P25:
        #endif
        #ifdef CONFIG_YSF
        case OPMODE_YSF:
        #endif
        #ifdef CONFIG_DSTAR
        case OPMODE_DSTAR:
        #endif
            return true;
        default:
            return false;
    }
}

/**
 * @return true while a call is heard: the squelch open in FM, a call
 * decoded in M17, DMR, NXDN, P25 and YSF.
 */
static bool _ui_scanHeard(void)
{
    switch(state.channel.mode)
    {
        #ifdef CONFIG_DMR_RX
        case OPMODE_DMR:
        {
            struct dmrStatus ds;
            dmr_getStatus(&ds);
            for(int i = 0; i < 3; i++)
                if(ds.slot[i].active)
                    return true;
            return false;
        }
        #endif
        #ifdef CONFIG_NXDN_RX
        case OPMODE_NXDN:
        {
            struct nxdnStatus ns;
            nxdn_getStatus(&ns);
            return ns.current.active;
        }
        #endif
        #ifdef CONFIG_P25
        case OPMODE_P25:
            return p25Status_active();
        #endif
        #ifdef CONFIG_YSF
        case OPMODE_YSF:
            return ysf_statusActive();
        #endif
        #ifdef CONFIG_DSTAR
        case OPMODE_DSTAR:
            return dstarStatus_active();
        #endif
        default:
            return rtx_rxSquelchOpen();
    }
}

/** The next memory channel of the modes scanned */
static void _ui_scanHopMemory(bool *sync_rtx)
{
    uint16_t count = ui_state.scan_count;
    int32_t idx = state.channel_index;
    uint8_t mode = state.channel.mode;

    for(uint16_t tries = 0; tries < count; tries++)
    {
        idx = (idx + ui_state.scan_dir + count) % count;
        if((_ui_fsm_loadChannel((int16_t)idx, sync_rtx) != -1)
           && (state.channel_index == idx)
           && _ui_scanModeOk(state.channel.mode))
            break;
    }
    ui_state.scan_switched = (state.channel.mode != mode);
}

/** The next frequency, one step on, within the band of the current one */
static void _ui_scanHopVfo(bool *sync_rtx)
{
    const hwInfo_t *hw = platform_getHwInfo();
    freq_t rx = state.channel.rx_frequency;
    int32_t shift = (int32_t)(state.channel.tx_frequency - rx);
    freq_t step = freq_steps[state.step_index];
    freq_t lo = hw->uhf_minFreq * 1000000u;
    freq_t hi = hw->uhf_maxFreq * 1000000u;

    if(hw->vhf_band && (rx <= hw->vhf_maxFreq * 1000000u))
    {
        lo = hw->vhf_minFreq * 1000000u;
        hi = hw->vhf_maxFreq * 1000000u;
    }

    if(ui_state.scan_dir > 0)
        rx = (rx + step > hi) ? lo : rx + step;
    else
        rx = (rx < lo + step) ? hi : rx - step;

    state.channel.rx_frequency = rx;
    state.channel.tx_frequency = rx + shift;
    if(!_ui_freq_check_limits(state.channel.tx_frequency))
        state.channel.tx_frequency = rx;
    state.vfo_channel = state.channel;
    *sync_rtx = true;
}

static void _ui_scanHop(long long now, bool *sync_rtx)
{
    ui_state.scan_switched = false;
    if(state.ui_screen == MAIN_MEM)
        _ui_scanHopMemory(sync_rtx);
    else
        _ui_scanHopVfo(sync_rtx);

    ui_state.scan_stopped = false;
    ui_state.scan_opens = 0;
    ui_state.scan_tick = now;
}

static void _ui_scanStop(void)
{
    ui_state.scan_on = false;
    ui_state.scan_stopped = false;
}

/**
 * Long 0 on the main screens: start scanning upwards. In memory mode from
 * FM, M17, DMR or NXDN, in VFO mode from FM.
 */
static void _ui_scanStart(bool *sync_rtx)
{
    ui_state.scan_mode = state.channel.mode;
    if(!_ui_scanModeOk(state.channel.mode))
        return;

    if(state.ui_screen == MAIN_MEM)
    {
        ui_state.scan_count = _ui_scanChannelCount();
        if(ui_state.scan_count < 2)
            return;
    }

    ui_state.scan_from_index = (int16_t)state.channel_index;
    ui_state.scan_from = state.channel;
    ui_state.scan_on = true;
    ui_state.scan_dir = 1;
    _ui_scanHop(getTick(), sync_rtx);
}

/** Stopped on the keypad: back on the channel it started from */
static void _ui_scanStopBack(bool *sync_rtx)
{
    _ui_scanStop();
    if(state.ui_screen == MAIN_MEM)
    {
        _ui_fsm_loadChannel(ui_state.scan_from_index, sync_rtx);
    }
    else
    {
        state.channel = ui_state.scan_from;
        state.vfo_channel = state.channel;
        *sync_rtx = true;
    }
}

/**
 * Keys while scanning: up and down turn it that way and hop at once; green
 * while it waits on a signal stops it there, any other key stops it back on
 * the channel it started from.
 *
 * @return true if the key was used.
 */
static bool _ui_scanKey(kbd_msg_t msg, bool *sync_rtx)
{
    if(!ui_state.scan_on)
        return false;

    // Releases, and the long press of the key that started it
    if((msg.keys == 0) || msg.long_press)
        return true;

    if(msg.keys & (KEY_UP | KNOB_RIGHT))
    {
        ui_state.scan_dir = 1;
        _ui_scanHop(getTick(), sync_rtx);
    }
    else if(msg.keys & (KEY_DOWN | KNOB_LEFT))
    {
        ui_state.scan_dir = -1;
        _ui_scanHop(getTick(), sync_rtx);
    }
    else if((msg.keys & KEY_ENTER) && ui_state.scan_stopped)
    {
        _ui_scanStop();
    }
    else
    {
        _ui_scanStopBack(sync_rtx);
    }
    return true;
}

/**
 * On each status update: hop on, stop on a signal, or go on after one.
 */
static void _ui_scanTick(long long now, bool *sync_rtx)
{
    if(!ui_state.scan_on)
        return;

    // Out of the main screens, out of the modes scanned (side key + 5) or
    // transmitting (PTT or VOX): over
    bool main = (state.ui_screen == MAIN_MEM) || (state.ui_screen == MAIN_VFO);
    bool tx = platform_getPttStatus()
           || (rtx_getCurrentStatus().opStatus == TX);
    if(!main || !_ui_scanModeOk(state.channel.mode) || tx)
    {
        _ui_scanStop();
        return;
    }

    bool fm = (state.channel.mode == OPMODE_FM);
    bool open = _ui_scanHeard();

    if(ui_state.scan_stopped)
    {
        if(open)
            ui_state.scan_heard = now;

        bool resume = false;
        if(state.settings.scanResume == SCAN_RESUME_TIME)
            resume = (now - ui_state.scan_tick) >= SCAN_TIME_MS;
        else
            resume = (now - ui_state.scan_heard) >= SCAN_CARRIER_MS;
        if(resume)
            _ui_scanHop(now, sync_rtx);
        return;
    }

    long long since = now - ui_state.scan_tick;
    if(since < (ui_state.scan_switched ? SCAN_SWITCH_SETTLE_MS
                                       : SCAN_SETTLE_MS))
        return;

    if(open)
    {
        // A digital call is decoded: no need to see it twice
        if(fm && (++ui_state.scan_opens < SCAN_OPENS))
            return;
        if(state.settings.scanResume == SCAN_RESUME_STOP)
        {
            _ui_scanStop();
            return;
        }
        ui_state.scan_stopped = true;
        ui_state.scan_tick = now;
        ui_state.scan_heard = now;
        return;
    }
    ui_state.scan_opens = 0;

    // A carrier, but the tone squelch is still closed: wait a little for
    // the tone, unless it is someone else's
    rssi_t sql = -127 + (state.settings.sqlLevel * 66) / 15;
    if(fm && state.channel.fm.rxToneEn && (rtx_getRssi() > sql + 1)
       && (since < SCAN_TONE_MS))
        return;

    // A carrier on a digital channel: wait a little for a call to be
    // decoded there; none, go on at once
    if(!fm)
    {
        rssi_t carrier = (state.settings.sqlLevel == 0) ? SCAN_CARRIER_DBM
                                                        : sql;
        long long wait = (state.channel.mode == OPMODE_DMR) ? SCAN_DMR_MS
                                                            : SCAN_DIGITAL_MS;
        if(ui_state.scan_switched)
            wait += SCAN_SWITCH_SETTLE_MS;
        if((rtx_getRssi() > carrier) && (since < wait))
            return;
    }

    _ui_scanHop(now, sync_rtx);
}

/* Custom Range Scanner with live CTCSS/DCS readout (Menu > Range scan) */
static bool rscanActive = false;

static void _ui_rscanClearTone(void)
{
    ui_state.rscan_tone = 0;
    ui_state.rscan_cand_tone = 0;
    ui_state.rscan_cand_hits = 0;
}

#ifdef CONFIG_FAST_COPY
static uint16_t _ui_rscanSnapTone(uint16_t raw)
{
    if(raw == 0)
        return 0;
    if((raw & RTX_TONE_DCS) != 0)
        return raw;

    uint16_t bestDiff = 0xffff;
    uint16_t bestTone = 0;
    for(uint8_t i = 0; i < CTCSS_FREQ_NUM; i++)
    {
        uint16_t d = (ctcss_tone[i] > raw) ? (uint16_t)(ctcss_tone[i] - raw)
                                           : (uint16_t)(raw - ctcss_tone[i]);
        if(d < bestDiff)
        {
            bestDiff = d;
            bestTone = ctcss_tone[i];
        }
    }
    return (bestDiff <= 15u) ? bestTone : 0;
}

static bool _ui_rscanToneMatch(uint16_t a, uint16_t b)
{
    if((a == 0) || (b == 0))
        return false;
    if(((a & RTX_TONE_DCS) != 0) || ((b & RTX_TONE_DCS) != 0))
        return a == b;
    uint16_t d = (a > b) ? (uint16_t)(a - b) : (uint16_t)(b - a);
    return d <= 15u;
}
#endif

static void _ui_rscanApplyToneToChannel(channel_t *ch, uint16_t tone)
{
    if(tone == 0)
    {
        ch->fm.rxToneEn = 0;
        ch->fm.txToneEn = 0;
        return;
    }

    uint8_t idx = 0;
    bool dcs = (tone & RTX_TONE_DCS) != 0;
    if(dcs)
    {
        for(uint8_t i = 0; i < DCS_CODE_NUM; i++)
        {
            if(dcs_code[i] == (tone & 0x1ffu))
                idx = i;
        }
    }
    else
    {
        uint16_t best = 0xffff;
        for(uint8_t i = 0; i < CTCSS_FREQ_NUM; i++)
        {
            uint16_t d = (ctcss_tone[i] > tone) ? (uint16_t)(ctcss_tone[i] - tone)
                                                : (uint16_t)(tone - ctcss_tone[i]);
            if(d < best)
            {
                best = d;
                idx = i;
            }
        }
    }
    bool inv = (tone & RTX_TONE_DCS_INV) != 0;
    ch->fm.rxToneEn = 1;
    ch->fm.txToneEn = 1;
    ch->fm.rxTone = idx;
    ch->fm.txTone = idx;
    ch->rxDcs = dcs ? 1 : 0;
    ch->txDcs = dcs ? 1 : 0;
    ch->rxDcsInv = (dcs && inv) ? 1 : 0;
    ch->txDcsInv = (dcs && inv) ? 1 : 0;
}

static void _ui_rscanStart(bool *sync_rtx)
{
    uint32_t lo = state.settings.scanRangeLo;
    uint32_t hi = state.settings.scanRangeHi;
    if((lo == 0) || (hi == 0) || (lo >= hi)
       || !_ui_freq_check_limits(lo) || !_ui_freq_check_limits(hi))
        return;

    ui_state.rscan_saved = state.channel;
    ui_state.rscan_saved_scr = ui_state.last_main_state;
    state.channel.mode = OPMODE_FM;
    state.channel.rx_frequency = lo;
    state.channel.tx_frequency = lo;
    state.channel.rx_only = 1;
    state.channel.fm.rxToneEn = 0;
    state.channel.fm.txToneEn = 0;
    state.channel.name[0] = '\0';

    ui_state.rscan_busy = false;
    ui_state.rscan_tick = getTick();
    _ui_rscanClearTone();
    rscanActive = true;
    state.ui_screen = RANGE_SCAN;
    state.txDisable = true;
    *sync_rtx = true;
}

static void _ui_rscanStep(int dir, long long now, bool *sync_rtx)
{
    uint32_t lo = state.settings.scanRangeLo;
    uint32_t hi = state.settings.scanRangeHi;
    uint8_t si = (state.settings.scanRangeStep < n_freq_steps)
                     ? state.settings.scanRangeStep : 4;
    uint32_t step = freq_steps[si];
    uint32_t cur = state.channel.rx_frequency;

    if(dir >= 0)
    {
        if((cur + step > hi) || (cur + step < cur))
            cur = lo;
        else
            cur += step;
        if(!_ui_freq_check_limits(cur))
        {
            const hwInfo_t *hw = platform_getHwInfo();
            uint32_t uhfMin = (hw != NULL && hw->uhf_band)
                                  ? (uint32_t)hw->uhf_minFreq * 1000000U : 0;
            if((uhfMin != 0) && (cur < uhfMin) && (uhfMin <= hi))
                cur = uhfMin;
            else
                cur = lo;
        }
    }
    else
    {
        if(cur < lo + step)
            cur = hi;
        else
            cur -= step;
        if(!_ui_freq_check_limits(cur))
        {
            const hwInfo_t *hw = platform_getHwInfo();
            uint32_t vhfMax = (hw != NULL && hw->vhf_band)
                                  ? (uint32_t)hw->vhf_maxFreq * 1000000U : 0;
            if((vhfMax != 0) && (cur > vhfMax) && (vhfMax >= lo))
                cur = vhfMax;
            else
                cur = hi;
        }
    }

    state.channel.rx_frequency = cur;
    state.channel.tx_frequency = cur;
    ui_state.rscan_busy = false;
    ui_state.rscan_tick = now;
    _ui_rscanClearTone();
    *sync_rtx = true;
}

static void _ui_rscanLeaveRestore(bool *sync_rtx)
{
    state.channel = ui_state.rscan_saved;
    ui_state.rscan_busy = false;
    _ui_rscanClearTone();
    rscanActive = false;
    *sync_rtx = true;
}

static void _ui_rscanTick(long long now, bool *sync_rtx)
{
    if(!rscanActive || (state.ui_screen != RANGE_SCAN))
        return;

    bool open = rtx_rxSquelchOpen();
    if(ui_state.rscan_busy)
    {
        if(open)
        {
            ui_state.rscan_tick = now;
#ifdef CONFIG_FAST_COPY
            uint16_t raw = radio_readRxTone();
            if(raw != 0)
            {
                if((ui_state.rscan_cand_tone != 0)
                   && _ui_rscanToneMatch(raw, ui_state.rscan_cand_tone))
                {
                    if(ui_state.rscan_cand_hits < 2)
                        ui_state.rscan_cand_hits++;
                    if(ui_state.rscan_cand_hits >= 2)
                    {
                        uint16_t snapped = _ui_rscanSnapTone(raw);
                        if(snapped != 0)
                            ui_state.rscan_tone = snapped;
                    }
                }
                else
                {
                    ui_state.rscan_cand_tone = raw;
                    ui_state.rscan_cand_hits = 1;
                }
            }
#endif
        }
        else if((now - ui_state.rscan_tick) >= SCAN_CARRIER_MS)
        {
            _ui_rscanStep(1, now, sync_rtx);
        }
        return;
    }

    if((now - ui_state.rscan_tick) < SCAN_SETTLE_MS)
        return;

    if(open)
    {
        ui_state.rscan_busy = true;
        ui_state.rscan_tick = now;
        _ui_rscanClearTone();
    }
    else
    {
        _ui_rscanStep(1, now, sync_rtx);
    }
}
#endif

/**
 * A frequency typed on a menu row in edit mode (Band scope Center, APRS
 * Custom, Dual watch, Range scan, Channel edit): digits add up in
 * new_rx_frequency, green takes it into *hz if the radio can tune it,
 * red drops it.
 */
static void _ui_freqTypeKey(kbd_msg_t msg, uint32_t *hz)
{
    if(input_isNumberPressed(msg) && (ui_state.input_position < FREQ_DIGITS))
    {
        ui_state.input_position++;
        ui_state.new_rx_frequency = _ui_freq_add_digit(
            ui_state.new_rx_frequency, ui_state.input_position,
            input_getPressedNumber(msg));
    }
    else if((msg.keys & KEY_ENTER)
            && _ui_freq_check_limits(ui_state.new_rx_frequency))
    {
        *hz = ui_state.new_rx_frequency;
        ui_state.edit_mode = false;
    }
    else if(msg.keys & KEY_ESC)
        ui_state.edit_mode = false;
}

#ifdef CONFIG_APRS
/* In ui_modes.c */
extern void _ui_drawAprsMenu(ui_state_t *ui_state);
extern void _ui_drawAprsList(ui_state_t *ui_state);
extern void _ui_drawAprsDetail(ui_state_t *ui_state);

static void _ui_aprsSendBeacon(long long now)
{
    enum aprsTxResult r = aprs_sendBeacon(
        state.settings.callsign,
        (uint8_t)(state.settings.aprsSsid % 16u),
        state.settings.aprsBeaconMsg,
        state.settings.aprsLatE4,
        state.settings.aprsLonE4);
    switch(r)
    {
        case APRS_TX_OK:
            ui_state.aprs_toast = "Beacon queued";
            break;
        case APRS_TX_OFF:
            ui_state.aprs_toast = "APRS off";
            break;
        case APRS_TX_BAD:
            ui_state.aprs_toast = "Set callsign";
            break;
        case APRS_TX_BAND:
            ui_state.aprs_toast = "Out of band";
            break;
        case APRS_TX_FULL:
            ui_state.aprs_toast = "TX queue full";
            break;
        default:
            ui_state.aprs_toast = "Beacon error";
            break;
    }
    ui_state.aprs_toast_tick = now;
    ui_state.aprs_bcn_tick = now;
}
#endif

/* Dual-Watch / Priority Channel engine (Menu > Dual watch) */
#define DW_INTERVAL_MS 1500
#define DW_DWELL_MS    120
#define DW_HANG_MS     1500

bool ui_dwActive(void)
{
    return ui_state.dw_active;
}

static void _ui_dwRestore(bool *sync_rtx)
{
    if(!ui_state.dw_active)
        return;
    ui_state.dw_active = false;
    ui_state.dw_holding = false;
    ui_state.dw_tick = getTick();
    *sync_rtx = true;
}

static bool _ui_dwCanRun(void)
{
    if(!state.settings.dwEnabled || (state.settings.dwFreq == 0))
        return false;
    if(!_ui_freq_check_limits(state.settings.dwFreq))
        return false;
    if((state.ui_screen != MAIN_VFO) && (state.ui_screen != MAIN_MEM))
        return false;
    if(state.channel.mode != OPMODE_FM)
        return false;
#ifdef CONFIG_UI_FM_SCREEN
    if(ui_state.ch_entry_digits > 0)
        return false;
#endif
    if(platform_getPttStatus() || (rtx_getCurrentStatus().opStatus == TX))
        return false;
#ifdef CONFIG_SCAN
    if(ui_state.scan_on)
        return false;
#endif
#ifdef CONFIG_APRS
    if(aprs_requested())
        return false;
#endif
#ifdef CONFIG_SPECTRUM
    if(spectrum_requested())
        return false;
#endif
#ifdef CONFIG_FAST_COPY
    if(fastCopy_requested())
        return false;
#endif
    return true;
}

static void _ui_dwTick(long long now, bool *sync_rtx)
{
    if(!_ui_dwCanRun())
    {
        _ui_dwRestore(sync_rtx);
        return;
    }

    if(ui_state.dw_active)
    {
        if(rtx_rxSquelchOpen())
        {
            ui_state.dw_holding = true;
            ui_state.dw_tick = now;
        }
        else if(ui_state.dw_holding)
        {
            if((now - ui_state.dw_tick) >= DW_HANG_MS)
                _ui_dwRestore(sync_rtx);
        }
        else if((now - ui_state.dw_tick) >= DW_DWELL_MS)
        {
            _ui_dwRestore(sync_rtx);
        }
        return;
    }

    if(rtx_rxSquelchOpen())
    {
        ui_state.dw_tick = now;
        return;
    }
    if(ui_state.dw_tick == 0)
    {
        ui_state.dw_tick = now;
        return;
    }
    if((now - ui_state.dw_tick) < DW_INTERVAL_MS)
        return;
    if(state.settings.dwFreq == state.channel.rx_frequency)
    {
        ui_state.dw_tick = now;
        return;
    }

    ui_state.dw_active = true;
    ui_state.dw_holding = false;
    ui_state.dw_tick = now;
    *sync_rtx = true;
}

#ifdef CONFIG_SPECTRUM
/* In ui_modes.c */
extern void _ui_drawSpectrum(ui_state_t *ui_state);
extern void _ui_drawSpectrumMenu(ui_state_t *ui_state);

#define SPECTRUM_MIN_HZ 136000000u
#define SPECTRUM_MAX_HZ 600000000u

/* The view kept inside the radio's range, and the cursor inside the view */
static void _ui_spectrumView(void)
{
    uint32_t step = _ui_spectrumStep(ui_state.spec_zoom);
    uint32_t half = step * (SPECTRUM_BINS / 2);

    if(ui_state.spec_center < SPECTRUM_MIN_HZ + half)
        ui_state.spec_center = SPECTRUM_MIN_HZ + half;
    if(ui_state.spec_center > SPECTRUM_MAX_HZ - half)
        ui_state.spec_center = SPECTRUM_MAX_HZ - half;
    spectrum_setView(ui_state.spec_center, step);

    if(ui_state.spec_cursor < ui_state.spec_center - half)
        ui_state.spec_cursor = ui_state.spec_center - half;
    if(ui_state.spec_cursor > ui_state.spec_center + half - step)
        ui_state.spec_cursor = ui_state.spec_center + half - step;
}

/* The radio to the cursor, heard a while before the sweep goes on */
static void _ui_spectrumListen(bool *sync_rtx)
{
    if(!_ui_freq_check_limits(ui_state.spec_cursor))
        return;
    state.channel.rx_frequency = ui_state.spec_cursor;
    state.channel.tx_frequency = ui_state.spec_cursor;
    *sync_rtx = true;
    spectrum_hold(300);
}

/* Open the view around spec_center, the cursor in the middle */
static void _ui_spectrumStart(bool *sync_rtx)
{
    ui_state.spec_rx = state.channel.rx_frequency;
    ui_state.spec_tx = state.channel.tx_frequency;
    ui_state.spec_cursor = ui_state.spec_center;
    _ui_spectrumView();
    spectrum_start(ui_state.spec_center,
                   _ui_spectrumStep(ui_state.spec_zoom));
    if(ui_state.spec_cursor != state.channel.rx_frequency)
        _ui_spectrumListen(sync_rtx);
    state.ui_screen = SPECTRUM;
    state.txDisable = true;
    *sync_rtx = true;
}

/* Close the view: the radio back to the frequency it was on */
static void _ui_spectrumLeave(bool *sync_rtx)
{
    spectrum_stop();
    state.channel.rx_frequency = ui_state.spec_rx;
    state.channel.tx_frequency = ui_state.spec_tx;
    *sync_rtx = true;
}

/**
 * Side key + 0 in FM, on the main screens: the spectrum view, around the
 * frequency in use.
 */
static void _ui_spectrumOpen(bool *sync_rtx)
{
    ui_state.last_main_state = state.ui_screen;
    ui_state.spec_center = state.channel.rx_frequency;
    ui_state.spec_zoom = SPECTRUM_ZOOM_START;
    ui_state.spec_from_menu = false;
    _ui_spectrumStart(sync_rtx);
}

/**
 * Move the cursor; past an edge of the view, the view moves half its
 * width (or onto the cursor, for a step wider than that).
 */
static void _ui_spectrumMove(uint32_t delta, bool *sync_rtx)
{
    uint32_t half = _ui_spectrumStep(ui_state.spec_zoom) * (SPECTRUM_BINS / 2);
    uint32_t hz = ui_state.spec_cursor + delta;

    if(!_ui_freq_check_limits(hz))
        return;
    ui_state.spec_cursor = hz;
    if(hz >= ui_state.spec_center + half)
        ui_state.spec_center += half;
    else if(hz < ui_state.spec_center - half)
        ui_state.spec_center -= half;
    if((hz >= ui_state.spec_center + half)
       || (hz < ui_state.spec_center - half))
        ui_state.spec_center = hz;
    _ui_spectrumView();
    _ui_spectrumListen(sync_rtx);
}

/**
 * Green in the spectrum view: the VFO to the cursor.
 */
static void _ui_spectrumTune(bool *sync_rtx)
{
    freq_t hz = ui_state.spec_cursor;
    if(!_ui_freq_check_limits(hz))
        return;

    if(ui_state.last_main_state == MAIN_MEM)
    {
        state.channel = state.vfo_channel;
    }
    else
    {
        state.channel.rx_frequency = ui_state.spec_rx;
        state.channel.tx_frequency = ui_state.spec_tx;
    }
    if(state.channel.mode != OPMODE_FM)
    {
#ifdef UI_MEMORY_BY_MODE
        if(state.channel.mode < ARRAY_SIZE(vfoOfMode))
        {
            vfoOfMode[state.channel.mode] = state.channel;
            vfoOfModeSet[state.channel.mode] = true;
        }
#endif
        memset(&state.channel.m17, 0, sizeof(state.channel.m17));
        state.channel.rxDcs = 0;
        state.channel.txDcs = 0;
        state.channel.rxDcsInv = 0;
        state.channel.txDcsInv = 0;
        state.channel.rx_only = 0;
    }
    state.channel.mode = OPMODE_FM;
    state.channel.rx_frequency = hz;
    state.channel.tx_frequency = hz;
    state.vfo_channel = state.channel;
    state.ui_screen = MAIN_VFO;
    state.txDisable = false;
    *sync_rtx = true;
}

/**
 * Keys of the spectrum view: the view stays put, up and down move the
 * cursor (and the radio) by the Band scope step, * and # zoom in and out,
 * green tunes the VFO to the cursor, red goes back.
 */
static void _ui_spectrumKey(kbd_msg_t msg, bool *sync_rtx)
{
    uint32_t pan = freq_steps[ui_state.spec_step_index];
    uint32_t was = ui_state.spec_cursor;

    if(msg.keys == 0)
        return;

    if(msg.keys & (KEY_UP | KNOB_RIGHT))
    {
        _ui_spectrumMove(pan, sync_rtx);
    }
    else if(msg.keys & (KEY_DOWN | KNOB_LEFT))
    {
        _ui_spectrumMove(-pan, sync_rtx);
    }
    else if(msg.long_press)
    {
        // Nothing held does more
    }
    else if(msg.keys & KEY_STAR)
    {
        if(ui_state.spec_zoom > 0)
            ui_state.spec_zoom--;
        _ui_spectrumView();
        if(ui_state.spec_cursor != was)
            _ui_spectrumListen(sync_rtx);
    }
    else if(msg.keys & KEY_HASH)
    {
        if(ui_state.spec_zoom + 1 < SPECTRUM_ZOOMS)
            ui_state.spec_zoom++;
        _ui_spectrumView();
        if(ui_state.spec_cursor != was)
            _ui_spectrumListen(sync_rtx);
    }
    else if(msg.keys & KEY_ENTER)
    {
        _ui_spectrumTune(sync_rtx);
        if(state.ui_screen != SPECTRUM)
            spectrum_stop();
    }
    else if(msg.keys & KEY_ESC)
    {
        _ui_spectrumLeave(sync_rtx);
        state.ui_screen = ui_state.spec_from_menu ? SPECTRUM_MENU
                                                  : ui_state.last_main_state;
        if(!ui_state.spec_from_menu)
            state.txDisable = false;
    }
}
#endif

static void _ui_menuBack(uint8_t prev_state);

#ifdef CONFIG_TETRA
/** Leave the calls list: to the menu or the main screen it came from */
static void _ui_callsLeave(void)
{
    if(ui_state.calls_from_menu)
    {
#ifdef UI_CALL_HISTORY
        // Back to Menu > Saved calls, on the mode's row
        state.ui_screen = CALLS_MENU;
        ui_state.menu_selected = 0;
        for(uint8_t m = 0; m < HISTORY_MODES; m++)
            if(callsMenuModes[m] == _ui_callListModeGet())
                ui_state.menu_selected = m;
#else
        _ui_menuBack(MENU_TOP);
#endif
    }
    else
        state.ui_screen = ui_state.last_main_state;
}

#ifdef CONFIG_TETRA_CALLREC
/** @return the saved call playing, 0 if none */
static uint32_t _ui_callPlaying(void)
{
    uint32_t seq = 0;
    uint16_t played, length;
    return tetraCallRec_playing(&seq, &played, &length) ? seq : 0;
}
#endif

/**
 * Keys of the calls list: up / down select, green shows one in detail,
 * red or 0 goes back (red first stops a saved call playing).
 */
static void _ui_callsKey(kbd_msg_t msg)
{
    if(msg.long_press)
        return;

    uint16_t count = _ui_callCount();
#ifdef UI_CALL_HISTORY
    // * and # (or left and right): the other modes' calls
    if(msg.keys & (KEY_STAR | KEY_HASH | KEY_LEFT | KEY_RIGHT))
    {
        int dir = (msg.keys & (KEY_HASH | KEY_RIGHT)) ? 1 : -1;
        if(_ui_callListModeGet() != OPMODE_NONE)
            _ui_callListMode(_ui_historyNeighbour(_ui_callListModeGet(), dir));
        ui_state.menu_selected = 0;
        return;
    }
#endif
    if(msg.keys & (KEY_UP | KNOB_LEFT))
    {
        if(ui_state.menu_selected > 0)
            ui_state.menu_selected--;
    }
    else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
    {
        if(ui_state.menu_selected + 1 < count)
            ui_state.menu_selected++;
    }
    else if(msg.keys & KEY_ENTER)
    {
        if(ui_state.menu_selected < count)
        {
            ui_state.saved_delete_armed = false;
            state.ui_screen = TETRA_RECENT_DETAIL;
        }
    }
    else if(msg.keys & (KEY_ESC | KEY_0))
    {
        #ifdef CONFIG_TETRA_CALLREC
        if((msg.keys & KEY_ESC) && _ui_callPlaying() != 0)
        {
            tetraCallRec_stop();
            return;
        }
        #endif
        _ui_callsLeave();
    }
}

/** Hold the talkgroup (or radio) of a call, back on the main screen */
static void _ui_callHold(const struct uiCall *c)
{
    if(c->mode != OPMODE_TETRA)
        return;
    uint32_t ssi = (c->dst != 0) ? c->dst : c->src;
    if(ssi != 0)
        tetraIds_hold(ssi);
    state.ui_screen = ui_state.calls_from_menu ? MAIN_VFO
                                               : ui_state.last_main_state;
}

/**
 * Keys of one call in detail. Green, when let go: plays a saved call (on
 * the one playing: stops), else holds its talkgroup. Held twice: deletes
 * the recording. # holds the talkgroup. Red stops it playing, else goes
 * back to the list.
 */
static void _ui_callDetailKey(kbd_msg_t msg)
{
    static bool greenHeld;
    struct uiCall c;

    if(!_ui_callAt(ui_state.menu_selected, &c))
    {
        greenHeld = false;
        if(msg.keys & KEY_ESC)
            state.ui_screen = TETRA_RECENT;
        return;
    }

    #ifdef CONFIG_TETRA_CALLREC
    uint32_t seq = _ui_callPlaying();
    #endif

    if(greenHeld && (msg.keys & KEY_ENTER) == 0)
    {
        greenHeld = false;
        ui_state.saved_delete_armed = false;
        #ifdef CONFIG_TETRA_CALLREC
        if(c.saved)
        {
            if(seq == c.seq)
                tetraCallRec_stop();
            else
                tetraCallRec_play(c.seq);
        }
        else
        #endif
        _ui_callHold(&c);
        if(msg.keys == 0)
            return;
    }

    if(msg.long_press)
    {
        #ifdef CONFIG_TETRA_CALLREC
        if(greenHeld && (msg.keys & KEY_ENTER) && c.saved)
        {
            if(!ui_state.saved_delete_armed)
            {
                ui_state.saved_delete_armed = true;
            }
            else
            {
                if(seq == c.seq)
                    tetraCallRec_stop();
                callStore_delete(c.seq);
                ui_state.saved_delete_armed = false;
                state.ui_screen = TETRA_RECENT;
            }
        }
        #endif
        greenHeld = false;
        return;
    }

    if(msg.keys & KEY_ENTER)
    {
        greenHeld = true;
    }
    else if(msg.keys & KEY_HASH)
    {
        ui_state.saved_delete_armed = false;
        _ui_callHold(&c);
    }
    else if(msg.keys & KEY_ESC)
    {
        ui_state.saved_delete_armed = false;
        #ifdef CONFIG_TETRA_CALLREC
        if(seq != 0)
        {
            tetraCallRec_stop();
            return;
        }
        #endif
        state.ui_screen = TETRA_RECENT;
    }
}
#endif

#ifdef CONFIG_DTMF
/**
 * Keypad keys while transmitting in FM: their DTMF tones, for as long as
 * they are held. # is 1750 Hz instead with Settings > FM > # in TX.
 *
 * @return true if the key was used.
 */
static bool _ui_dtmfKey(kbd_msg_t msg)
{
    bool tx = (state.channel.mode == OPMODE_FM)
           && (rtx_getCurrentStatus().opStatus == TX);
    bool held = dtmf_current() != 0;

    if (!tx) {
        if (held)
            dtmf_key(0);
        return false;
    }

    char key = 0;
    keyboard_t number = msg.keys & KBD_NUM_MASK;
    if (number != 0 && msg.keys == number && (number & (number - 1)) == 0)
        key = (char)('0' + __builtin_ctz(number));
    else if (msg.keys == KEY_STAR)
        key = '*';
    else if (msg.keys == KEY_HASH && !state.settings.txHash1750)
        key = '#';

    if (key != 0) {
        dtmf_key(key);
        return true;
    }
    if (held && (msg.keys & (KBD_NUM_MASK | KEY_STAR | KEY_HASH)) == 0) {
        dtmf_key(0);
        return msg.keys == 0;
    }
    return false;
}
#endif

#ifdef CONFIG_REPLAY
#ifdef CONFIG_TORCH
/**
 * P1, on any screen: the torch on top of the radio on or off. Acts when
 * let go; held, nothing.
 *
 * @return true if the key was used.
 */
static bool _ui_torchKey(kbd_msg_t msg)
{
    static bool pending;
    static bool on;

    if (pending && (msg.keys & KEY_F1) == 0) {
        pending = false;
        on = !on;
        if (on)
            platform_ledOn(WHITE);
        else
            platform_ledOff(WHITE);
        return msg.keys == 0;
    }
    if ((msg.keys & KEY_F1) == 0)
        return false;

    pending = !msg.long_press;
    return true;
}
#endif

/* In ui_modes.c */
extern void _ui_drawReplay(void);
extern long long replayNothingUntil;

/**
 * P2 on the main screens and the FM radio: instant replay of the last
 * transmission received; again while it plays, the one before. Held, it
 * stops. Acts when let go, so that holding it only stops. Red stops it too,
 * on any screen, and does nothing else until let go.
 *
 * @return true if the key was used.
 */
static bool _ui_replayKey(kbd_msg_t msg)
{
    static bool pending;
    static bool redStopped;

    // Red while a replay plays: stopped, and the press used up (held on, or
    // let go, it would go back or switch modes)
    if (redStopped) {
        if (msg.keys & KEY_ESC)
            return true;
        redStopped = false;
        if (msg.keys == 0)
            return true;
    }
    if (msg.keys & KEY_ESC) {
        struct replayStatus r;
        replay_get(&r);
        if (r.playing) {
            pending = false;
            replay_stop();
            redStopped = true;
            return true;
        }
    }


    bool here = (state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM);
    #ifdef CONFIG_BCAST_FM
    here = here || (state.ui_screen == BCAST_FM);
    #endif
    if (!here) {
        pending = false;
        return false;
    }

    if (pending && (msg.keys & KEY_F2) == 0) {
        pending = false;
        struct replayStatus r;
        replay_get(&r);
        if (r.count == 0)
            replayNothingUntil = getTick() + 2000;
        replay_play();
        return msg.keys == 0;
    }
    if ((msg.keys & KEY_F2) == 0)
        return false;

    if (msg.long_press) {
        pending = false;
        replay_stop();
    } else {
        pending = true;
    }
    return true;
}
#endif

#ifdef CONFIG_BCAST_FM
/* In ui_modes.c */
extern void _ui_drawBcast(ui_state_t *ui_state);

/* A short message on the broadcast FM screen lasts this long */
#define BCAST_NOTE_MS 1500

static void _ui_bcastNote(const char *note)
{
    ui_state.bcast_note = note;
    ui_state.bcast_note_tick = getTick();
}

/** The station listened to, kept in the settings */
static uint32_t _ui_bcastHz(void)
{
    struct bcastStatus st;
    bcast_get(&st);
    if (st.state != BCAST_OFF)
        return st.hz;
    return bcast_clamp((uint32_t)state.settings.bcastFreq * 100000u);
}

static void _ui_bcastTune(uint32_t hz)
{
    hz = bcast_clamp(hz);
    state.settings.bcastFreq = (uint16_t)(hz / 100000u);
    bcast_tune(hz);
}

/**
 * Menu > FM radio: listen to broadcast FM, on the station last listened to.
 */
static void _ui_bcastOpen(bool *sync_rtx)
{
    // PTT still transmits on the channel, as on the main screens
    state.txDisable = false;
    *sync_rtx = true;
    ui_state.bcast_digits[0] = '\0';
    ui_state.bcast_pending = 0;
    ui_state.bcast_note = NULL;
    if (state.channel.mode == OPMODE_FM)
        bcast_start(bcast_clamp((uint32_t)state.settings.bcastFreq * 100000u));
    state.ui_screen = BCAST_FM;
}

static void _ui_bcastClose(void)
{
    if (bcast_requested())
        state.settings.bcastFreq = (uint16_t)(_ui_bcastHz() / 100000u);
    bcast_stop();
    state.ui_screen = ui_state.last_main_state;
}

/**
 * A frequency typed: 3 digits (98.1), or 4 from 100 MHz up (101.5). Green
 * takes fewer as whole MHz (88 for 88.0).
 *
 * @param whole: green was pressed.
 * @return true if the digits were used.
 */
static bool _ui_bcastTyped(bool whole)
{
    const char *d = ui_state.bcast_digits;
    size_t n = strlen(d);
    size_t full = (d[0] == '1') ? 4 : 3;
    uint32_t v = (uint32_t)atoi(d);

    if (n == 0)
        return false;
    if (n < full && !whole)
        return false;

    uint32_t hz = (n == full) ? v * 100000u : v * 1000000u;
    ui_state.bcast_digits[0] = '\0';
    if (hz < BCAST_MIN_HZ || hz > BCAST_MAX_HZ) {
        _ui_bcastNote("not in 87.5-108");
        return true;
    }
    _ui_bcastTune(hz);
    return true;
}

/** The next saved station up (+1) or down (-1) from the one playing */
static void _ui_bcastPreset(int dir)
{
    uint16_t now = (uint16_t)(_ui_bcastHz() / 100000u);
    int idx = -1;

    for (int i = 0; i < BCAST_PRESETS; i++) {
        if (state.settings.bcastPreset[i] == now)
            idx = i;
    }
    for (int k = 1; k <= BCAST_PRESETS; k++) {
        int i = ((idx < 0 ? (dir > 0 ? -1 : 0) : idx) + dir * k
                 + 2 * BCAST_PRESETS) % BCAST_PRESETS;
        if (state.settings.bcastPreset[i] != 0) {
            _ui_bcastTune((uint32_t)state.settings.bcastPreset[i] * 100000u);
            return;
        }
    }
    _ui_bcastNote("no stations saved");
}

/**
 * Keys of the broadcast FM screen: up / down tune 100 kHz, held they seek;
 * numbers type a frequency, held they save the station there; * and #
 * go through the saved stations; red goes back. A number or arrow acts when
 * let go, so that holding it does only its long press.
 */
static void _ui_bcastKey(kbd_msg_t msg)
{
    static const char *saved[BCAST_PRESETS] = {
        "saved on 1", "saved on 2", "saved on 3", "saved on 4", "saved on 5",
        "saved on 6", "saved on 7", "saved on 8", "saved on 9",
    };
    uint32_t pending = ui_state.bcast_pending;
    bool fm = state.channel.mode == OPMODE_FM;

    if (msg.keys & KEY_ESC) {
        if (ui_state.bcast_digits[0] != '\0')
            ui_state.bcast_digits[0] = '\0';
        else
            _ui_bcastClose();
        ui_state.bcast_pending = 0;
        return;
    }
    if (!fm)
        return;

    // Let go before its long press: the short action
    if (pending != 0 && (msg.keys & pending) == 0) {
        ui_state.bcast_pending = 0;
        if (pending & (KEY_UP | KEY_DOWN)) {
            _ui_bcastTune(bcast_step(_ui_bcastHz(),
                                     (pending & KEY_UP) ? 1 : -1));
        } else {
            size_t n = strlen(ui_state.bcast_digits);
            if (n + 1 < sizeof(ui_state.bcast_digits)) {
                ui_state.bcast_digits[n] = '0' + __builtin_ctz(pending);
                ui_state.bcast_digits[n + 1] = '\0';
            }
            _ui_bcastTyped(false);
        }
        if (msg.keys == 0)
            return;
    }

    if (msg.long_press) {
        if (pending & (KEY_UP | KEY_DOWN)) {
            ui_state.bcast_pending = 0;
            ui_state.bcast_digits[0] = '\0';
            bcast_seek((pending & KEY_UP) ? 1 : -1);
        } else if (pending & KBD_NUM_MASK) {
            uint8_t n = (uint8_t)__builtin_ctz(pending);
            ui_state.bcast_pending = 0;
            if (n >= 1 && n <= BCAST_PRESETS) {
                state.settings.bcastPreset[n - 1] =
                    (uint16_t)(_ui_bcastHz() / 100000u);
                _ui_bcastNote(saved[n - 1]);
            }
        }
        return;
    }

    if (msg.keys == KEY_UP || msg.keys == KEY_DOWN) {
        ui_state.bcast_pending = msg.keys;
    } else if (msg.keys & KNOB_RIGHT) {
        _ui_bcastTune(bcast_step(_ui_bcastHz(), 1));
    } else if (msg.keys & KNOB_LEFT) {
        _ui_bcastTune(bcast_step(_ui_bcastHz(), -1));
    } else if (input_isNumberPressed(msg)) {
        keyboard_t number = msg.keys & KBD_NUM_MASK;
        if ((number & (number - 1)) == 0)
            ui_state.bcast_pending = number;
    } else if (msg.keys & KEY_STAR) {
        _ui_bcastPreset(-1);
    } else if (msg.keys & KEY_HASH) {
        _ui_bcastPreset(1);
    } else if (msg.keys & KEY_ENTER) {
        _ui_bcastTyped(true);
    }
}
#endif

#ifdef CONFIG_MEMCH
/* In ui_menu.c */
extern void _ui_drawSettingsMemory(ui_state_t *ui_state);

static void _ui_textInputReset(char *buf, size_t bufSize);
static void _ui_textInputKeypad(char *buf, uint8_t max_len, kbd_msg_t msg,
                                bool callsign);
static void _ui_textInputConfirm(char *buf);
static void _ui_textInputDel(char *buf);
static void _ui_menuUp(uint8_t menu_entries);
static void _ui_menuDown(uint8_t menu_entries);
static void _ui_menuBack(uint8_t prev_state);

/* Settings > FM > Memory channels: status shown in the title for a while */
static char memStatusText[24];

/** Open the memory channels, on the first slot or the one used last */
static void _ui_memoryOpen(void)
{
    state.ui_screen = SETTINGS_MEMORY;
    ui_state.mem_actions = false;
    ui_state.mem_naming = false;
    ui_state.mem_delete_armed = false;
    ui_state.mem_status = NULL;
}

/** The actions offered for a slot: all of them, or Save alone if empty */
static uint8_t _ui_memoryActionCount(uint8_t slot)
{
    return memch_used(slot) ? 4 : 1;
}

/** The n-th action offered for a slot */
static uint8_t _ui_memoryActionAt(uint8_t slot, uint8_t n)
{
    if (!memch_used(slot))
        return MEM_SAVE;
    return n;
}

/** Say what an action did, in the title: "Saved to M5" */
static void _ui_memoryStatus(const char *what, uint8_t slot)
{
    sniprintf(memStatusText, sizeof(memStatusText), "%s M%u", what, slot + 1);
    ui_state.mem_status = memStatusText;
}

/** Back from a slot's actions (or its name) to the list */
static void _ui_memoryToList(void)
{
    ui_state.mem_actions = false;
    ui_state.mem_naming = false;
    ui_state.mem_delete_armed = false;
}

/**
 * Settings > FM > Memory channels, the 200 slots of FM channels kept on the
 * radio (core/memch.h): the slots listed with their names and frequencies;
 * green on one shows what can be done with it: go to it, save the channel
 * in use to it, name it, clear it (green twice). Red goes back a step.
 */
static void _ui_memoryKeys(kbd_msg_t msg, bool *sync_rtx)
{
    uint8_t slot = ui_state.mem_slot;

    // Typing a name
    if(ui_state.mem_naming)
    {
        if(msg.keys & KEY_ENTER)
        {
            _ui_textInputConfirm(ui_state.new_name);
            char *p = ui_state.new_name;
            if(p[0] == '_')
                p[0] = '\0';
            if(memch_rename(slot, p) == 0)
                _ui_memoryStatus("Named", slot);
            else
                ui_state.mem_status = "Write failed";
            _ui_memoryToList();
        }
        else if(msg.keys & KEY_ESC)
        {
            ui_state.mem_naming = false;
        }
        else if(msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT))
        {
            _ui_textInputDel(ui_state.new_name);
        }
        else if(input_isCharPressed(msg))
        {
            _ui_textInputKeypad(ui_state.new_name, MEMCH_NAME_LEN, msg, false);
        }
        return;
    }

    if(msg.long_press)
        return;

    // A slot's actions
    if(ui_state.mem_actions)
    {
        uint8_t count = _ui_memoryActionCount(slot);
        if(msg.keys & (KEY_UP | KNOB_LEFT))
        {
            if(ui_state.mem_action > 0)
                ui_state.mem_action--;
            ui_state.mem_delete_armed = false;
        }
        else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
        {
            if(ui_state.mem_action + 1 < count)
                ui_state.mem_action++;
            ui_state.mem_delete_armed = false;
        }
        else if(msg.keys & KEY_ESC)
        {
            _ui_memoryToList();
        }
        else if(msg.keys & KEY_ENTER)
        {
            switch(_ui_memoryActionAt(slot, ui_state.mem_action))
            {
                case MEM_GO:
                {
                    // Saved channels come after the list's, in slot order
                    uint16_t n = 0;
                    for(uint8_t s = 0; s < slot; s++)
                        if(memch_used(s))
                            n++;
                    int base = 0;
#ifdef CONFIG_CHLIST
                    base = (int)chlist_channelCount();
#endif
                    _ui_memoryToList();
                    if(_ui_fsm_loadChannel((int16_t)(base + n), sync_rtx) != -1)
                    {
                        ui_state.last_main_state = MAIN_MEM;
                        state.ui_screen = MAIN_MEM;
                    }
                    break;
                }
                case MEM_SAVE:
                    if(state.channel.mode != OPMODE_FM)
                    {
                        ui_state.mem_status = "FM channels only";
                    }
                    else
                    {
#ifdef CONFIG_CHEDITS
                        chedits_cancelSaved(slot);
                        editedIndex = -1;
#endif
                        if(memch_save(slot, &state.channel) == 0)
                            _ui_memoryStatus("Saved to", slot);
                        else
                            ui_state.mem_status = "Write failed";
                    }
                    _ui_memoryToList();
                    break;
                case MEM_RENAME:
                    _ui_textInputReset(ui_state.new_name,
                                       sizeof(ui_state.new_name));
                    ui_state.mem_naming = true;
                    break;
                case MEM_DELETE:
                    if(!ui_state.mem_delete_armed)
                    {
                        ui_state.mem_delete_armed = true;
                        break;
                    }
#ifdef CONFIG_CHEDITS
                    chedits_cancelSaved(slot);
                    editedIndex = -1;
#endif
                    if(memch_delete(slot) == 0)
                        _ui_memoryStatus("Cleared", slot);
                    else
                        ui_state.mem_status = "Write failed";
                    _ui_memoryToList();
                    break;
            }
        }
        return;
    }

    // The list of slots
    ui_state.mem_status = NULL;
    if(msg.keys & (KEY_UP | KNOB_LEFT))
        ui_state.mem_slot = (uint8_t)((slot + MEMCH_SLOTS - 1) % MEMCH_SLOTS);
    else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
        ui_state.mem_slot = (uint8_t)((slot + 1) % MEMCH_SLOTS);
    else if(msg.keys & KEY_ENTER)
    {
        ui_state.mem_actions = true;
        ui_state.mem_action = 0;
        ui_state.mem_delete_armed = false;
    }
    else if(msg.keys & KEY_ESC)
    {
        // Back to Settings > FM, on Memory channels
        state.ui_screen = SETTINGS_FM;
        ui_state.menu_selected = FM_MEMORY;
    }
}
#endif

#ifdef CONFIG_UI_FM_SCREEN
/**
 * Take the frequency typed in the VFO, the digits not typed as 0: receive
 * on it, transmit with the repeater shift the VFO had (none if that is out
 * of band). No separate transmit frequency to type.
 */
static void _ui_fsm_applyVfoFreq(bool *sync_rtx)
{
    state.ui_screen = MAIN_VFO;
    if(ui_state.input_position == 0)
        return;

    freq_t rx = ui_state.new_rx_frequency;
    if(!_ui_freq_check_limits(rx))
    {
        vp_announceError(vpqInit);
        vp_play();
        return;
    }

    int32_t shift = (int32_t)(state.channel.tx_frequency
                              - state.channel.rx_frequency);
    freq_t tx = rx + shift;
    if(!_ui_freq_check_limits(tx))
        tx = rx;
    state.channel.rx_frequency = rx;
    state.channel.tx_frequency = tx;
#ifdef CONFIG_P25
    _ui_p25VfoFreqChanged(&state.channel);
#endif
    *sync_rtx = true;
    vp_announceFrequencies(rx, tx, vpqInit);
    vp_play();
}
#endif

static void _ui_fsm_insertVFONumber(kbd_msg_t msg, bool *sync_rtx)
{
    // Advance input position
    ui_state.input_position += 1;
    // clear any prompts in progress.
    vp_flush();
    // Save pressed number to calculate frequency and show in GUI
    ui_state.input_number = input_getPressedNumber(msg);
    // queue the digit just pressed.
    vp_queueInteger(ui_state.input_number);
    // queue  point if user has entered three digits.
    if (ui_state.input_position == 3)
        vp_queuePrompt(PROMPT_POINT);

    if(ui_state.input_set == SET_RX)
    {
        if(ui_state.input_position == 1)
            ui_state.new_rx_frequency = 0;
        // Calculate portion of the new RX frequency
        ui_state.new_rx_frequency = _ui_freq_add_digit(ui_state.new_rx_frequency,
                                                       ui_state.input_position,
                                                       ui_state.input_number);
        #ifdef CONFIG_UI_FM_SCREEN
        if(ui_state.input_position >= FREQ_DIGITS)
        {
            _ui_fsm_applyVfoFreq(sync_rtx);
            return;
        }
        #endif
        if(ui_state.input_position >= FREQ_DIGITS)
        {// queue the rx freq just completed.
            vp_queueFrequency(ui_state.new_rx_frequency);
            /// now queue tx as user has changed fields.
            vp_queuePrompt(PROMPT_TRANSMIT);
            // Switch to TX input
            ui_state.input_set = SET_TX;
            // Reset input position
            ui_state.input_position = 0;
            // Reset TX frequency
            ui_state.new_tx_frequency = 0;
        }
    }
    else if(ui_state.input_set == SET_TX)
    {
        if(ui_state.input_position == 1)
            ui_state.new_tx_frequency = 0;
        // Calculate portion of the new TX frequency
        ui_state.new_tx_frequency = _ui_freq_add_digit(ui_state.new_tx_frequency,
                                                       ui_state.input_position,
                                                       ui_state.input_number);
        if(ui_state.input_position >= FREQ_DIGITS)
        {
            // Save both inserted frequencies
            if(_ui_freq_check_limits(ui_state.new_rx_frequency) &&
               _ui_freq_check_limits(ui_state.new_tx_frequency))
            {
                state.channel.rx_frequency = ui_state.new_rx_frequency;
                state.channel.tx_frequency = ui_state.new_tx_frequency;
#ifdef CONFIG_P25
                _ui_p25VfoFreqChanged(&state.channel);
#endif
                *sync_rtx = true;
                // play is called at end.
                vp_announceFrequencies(state.channel.rx_frequency,
                                       state.channel.tx_frequency, vpqInit);
            }

            state.ui_screen = MAIN_VFO;
        }
    }

    vp_play();
}

#ifdef CONFIG_SCREEN_BRIGHTNESS
static void _ui_changeBrightness(int variation)
{
    state.settings.brightness += variation;

    // Max value for brightness is 100, min value is set to 5 to avoid complete
    //  display shutdown.
    if(state.settings.brightness > 100) state.settings.brightness = 100;
    if(state.settings.brightness < 5)   state.settings.brightness = 5;

    display_setBacklightLevel(state.settings.brightness);
}
#endif

#ifdef CONFIG_SCREEN_CONTRAST
static void _ui_changeContrast(int variation)
{
    if(variation >= 0)
        state.settings.contrast =
        (255 - state.settings.contrast < variation) ? 255 : state.settings.contrast + variation;
    else
        state.settings.contrast =
        (state.settings.contrast < -variation) ? 0 : state.settings.contrast + variation;

    display_setContrast(state.settings.contrast);
}
#endif

static void _ui_changeTimer(int variation)
{
    if ((state.settings.display_timer == TIMER_OFF && variation < 0) ||
        (state.settings.display_timer == TIMER_1H && variation > 0))
    {
        return;
    }

    state.settings.display_timer += variation;
}

static uint8_t _ui_dimPercent(void);

/**
 * The dim level one step up or down: 5, 10, 20 ... 90 %. A level typed in
 * between goes to the next step that way.
 *
 * @param dir: +1 or -1.
 */
static void _ui_changeDimLevel(int dir)
{
    int pct = _ui_dimPercent();
    if (dir > 0)
        pct = (pct < 10) ? 10 : (pct / DIM_LEVEL_STEP + 1) * DIM_LEVEL_STEP;
    else if (pct <= 10)
        pct = DIM_LEVEL_MIN;
    else
        pct = ((pct - 1) / DIM_LEVEL_STEP) * DIM_LEVEL_STEP;
    if (pct < DIM_LEVEL_MIN)
        pct = DIM_LEVEL_MIN;
    if (pct > DIM_LEVEL_MAX)
        pct = DIM_LEVEL_MAX;
    state.settings.dimLevel = (uint8_t)pct;
}

static void _ui_changeDimTimer(int variation)
{
    if ((state.settings.dimTimer == TIMER_OFF && variation < 0) ||
        (state.settings.dimTimer == TIMER_1H && variation > 0))
    {
        return;
    }

    state.settings.dimTimer += variation;
}

static void _ui_changeMacroLatch(bool newVal)
{
    state.settings.macroMenuLatch = newVal ? 1 : 0;
    vp_announceSettingsOnOffToggle(&currentLanguage->macroLatching,
                                   vp_getVoiceLevelQueueFlags(),
                                   state.settings.macroMenuLatch);
}

#ifdef CONFIG_M17
static inline void _ui_changeM17Can(int variation)
{
    uint8_t can = state.settings.m17_can;
    state.settings.m17_can = (can + variation) % 16;
}
#endif

static void _ui_changeVoiceLevel(int variation)
{
    uint8_t maxLevel = vp_isLoaded() ? vpHigh : vpBeep;
    if ((state.settings.vpLevel == vpNone && variation < 0) ||
        (state.settings.vpLevel >= maxLevel && variation > 0))
        {
            return;
        }

    state.settings.vpLevel += variation;
    if (state.settings.vpLevel > maxLevel)
        state.settings.vpLevel = maxLevel;

    // Force these flags to ensure the changes are spoken for levels 1 through 3.
    enum vpQueueFlags flags = vpqInit
                         | vpqAddSeparatingSilence
                         | vpqPlayImmediately;

    if (!vp_isPlaying())
    {
        flags |= vpqIncludeDescriptions;
    }

    vp_announceSettingsVoiceLevel(flags);
}

static void _ui_changePhoneticSpell(bool newVal)
{
    state.settings.vpPhoneticSpell = newVal ? 1 : 0;

    vp_announceSettingsOnOffToggle(&currentLanguage->phonetic,
                                   vp_getVoiceLevelQueueFlags(),
                                   state.settings.vpPhoneticSpell);
}

/**
 * The time of a display timer setting, in ms, or 0 for off.
 */
static long long _ui_timerMs(uint8_t timer)
{
    if (timer == TIMER_OFF)
        return 0;
    if (timer <= TIMER_30S)
        return 5000LL * timer;
    if (timer <= TIMER_5M)
        return 60000LL * (timer - (TIMER_1M - 1));
    if (timer <= TIMER_45M)
        return 60000LL * 15 * (timer - (TIMER_15M - 1));
    return 60LL * 60 * 1000;
}

bool _ui_checkStandby(long long time_since_last_event)
{
    if (standby)
    {
        return false;
    }

    long long ms = _ui_timerMs(state.settings.display_timer);
    return (ms != 0) && (time_since_last_event >= ms);
}

/**
 * The display is dimmed after the dim timer, when that comes before standby.
 */
static bool _ui_checkDim(long long time_since_last_event)
{
    if (standby || dimmed)
        return false;

    long long ms = _ui_timerMs(state.settings.dimTimer);
    return (ms != 0) && (time_since_last_event >= ms);
}

/** The dim level set, % of the brightness */
static uint8_t _ui_dimPercent(void)
{
    uint8_t pct = state.settings.dimLevel;
    return (pct == 0) ? DIM_LEVEL_DEFAULT : pct;
}

/**
 * The dimmed backlight: the dim level of the brightness set, at least 5%.
 */
static uint8_t _ui_dimLevel()
{
    uint8_t level = (uint8_t)(state.settings.brightness * _ui_dimPercent()
                              / 100);
    return (level < 5) ? 5 : level;
}

static void _ui_enterDim()
{
    dimmed = true;
    if (_ui_dimLevel() < state.settings.brightness)
        display_setBacklightLevel(_ui_dimLevel());
}

static void _ui_enterStandby()
{
    if(standby)
        return;

    standby = true;
    dimmed = false;
    redraw_needed = false;
    display_setBacklightLevel(0);
}

static bool _ui_exitStandby(long long now)
{
    last_event_tick = now;

    // A dimmed display is lit again, and the key still acts
    if (dimmed)
    {
        dimmed = false;
        display_setBacklightLevel(state.settings.brightness);
    }

    if(!standby)
        return false;

    standby = false;
    redraw_needed = true;
    display_setBacklightLevel(state.settings.brightness);

    return true;
}

// TODO: find a better home for this function
int _ui_handleToneSelectScroll(bool direction_up)
{
    bool tone_tx_enable = state.channel.fm.txToneEn;
    bool tone_rx_enable = state.channel.fm.rxToneEn;
    uint8_t tone_flags = tone_tx_enable << 1 | tone_rx_enable;

    if(direction_up)
        tone_flags++;
    else
        tone_flags--;

    tone_flags %= 4;
    tone_tx_enable = tone_flags >> 1;
    tone_rx_enable = tone_flags & 1;
    state.channel.fm.txToneEn = tone_tx_enable;
    state.channel.fm.rxToneEn = tone_rx_enable;

    return 1;
}

/* The radio modes built in, in the order a long 5 goes through them */
static const uint8_t uiModes[] = {
        OPMODE_FM,
        #ifdef CONFIG_M17
        OPMODE_M17,
        #endif
        #ifdef CONFIG_TETRA
        OPMODE_TETRA,
        #endif
        #ifdef CONFIG_DMR_RX
        OPMODE_DMR,
        #endif
        #ifdef CONFIG_NXDN_RX
        OPMODE_NXDN,
        #endif
        #ifdef CONFIG_P25
        OPMODE_P25,
        #endif
        #ifdef CONFIG_YSF
        OPMODE_YSF,
        #endif
        #ifdef CONFIG_DSTAR
        OPMODE_DSTAR,
        #endif
};
#define UI_MODE_COUNT (sizeof(uiModes) / sizeof(uiModes[0]))

/**
 * Change to a radio mode, to its own place (_ui_fsm_toModePlace()).
 */
static void _ui_setMode(uint8_t next, bool *sync_rtx,
                        enum vpQueueFlags queueFlags)
{
    #ifdef UI_MEMORY_BY_MODE
    if(_ui_fsm_toModePlace(state.channel.mode, next, sync_rtx))
    {
        vp_announceRadioMode(state.channel.mode, queueFlags);
        return;
    }
    #endif
    state.channel.mode = next;
    if(state.ui_screen == MAIN_VFO)
        state.channel.rx_only = 0;
#ifdef CONFIG_P25
    if(next == OPMODE_P25)
    {
        state.channel.bandwidth = BW_12_5;
        state.channel.p25.rxNac = 0;
        state.channel.p25.flags = 0;
        state.channel.p25.siteIdx = 0xFF;
        _ui_p25ApplySettings();
    }
#endif
#ifdef CONFIG_YSF
    if(next == OPMODE_YSF)
    {
        state.channel.bandwidth = BW_12_5;
        memset(&state.channel.ysf, 0, sizeof(state.channel.ysf));
        _ui_ysfApplySettings();
    }
#endif
#ifdef CONFIG_DSTAR
    if(next == OPMODE_DSTAR)
    {
        state.channel.bandwidth = BW_12_5;
#ifdef CONFIG_DSTAR_TX
        state.channel.rx_only = 0;
#else
        state.channel.rx_only = 1;
#endif
        memset(&state.channel.dstar, 0, sizeof(state.channel.dstar));
    }
#endif
    *sync_rtx = true;
    vp_announceRadioMode(state.channel.mode, queueFlags);
}

/**
 * Next radio mode: FM, M17, TETRA, DMR, NXDN (the ones built in). Side key + 5,
 * or a long 5 on the main screens.
 */
static void _ui_cycleMode(bool *sync_rtx, enum vpQueueFlags queueFlags)
{
    size_t i = 0;

    // An unknown mode goes back to the first, so that it is not locked out
    while((i < UI_MODE_COUNT) && (uiModes[i] != state.channel.mode))
        i++;
    #ifdef CONFIG_SPECTRUM
    // From the spectrum view (FM only): back to the main screen first, so
    // that memory mode stays memory mode
    if(state.ui_screen == SPECTRUM)
    {
        _ui_spectrumLeave(sync_rtx);
        state.ui_screen = ui_state.last_main_state;
        state.txDisable = false;
    }
    #endif
    #ifdef CONFIG_SCAN
    if(rscanActive || (state.ui_screen == RANGE_SCAN))
    {
        _ui_rscanLeaveRestore(sync_rtx);
        state.ui_screen = ui_state.rscan_saved_scr;
        state.txDisable = false;
    }
    #endif
    _ui_setMode(uiModes[(i + 1) % UI_MODE_COUNT], sync_rtx, queueFlags);
}

/* Settings changed from outside the UI (ui_settingsChanged()) */
static volatile bool settingsChanged = false;

void ui_settingsChanged(void)
{
    settingsChanged = true;
    ui_pushEvent(EVENT_STATUS, 0);
}

/**
 * Settings changed from outside: the backlight as they say (dimmed, or off
 * in standby, as it was) and the rtx configured again (squelch, M17).
 */
static void _ui_takeSettingsChange(bool *sync_rtx)
{
    if(!settingsChanged)
        return;
    settingsChanged = false;
    if(!standby)
        display_setBacklightLevel(dimmed ? _ui_dimLevel()
                                         : state.settings.brightness);
#ifdef CONFIG_DMR_RX
    _ui_dmrApplySettings();
#endif
#ifdef CONFIG_NXDN_RX
    _ui_nxdnApplySettings();
#endif
#ifdef CONFIG_P25
    _ui_p25ApplySettings();
#endif
#ifdef CONFIG_YSF
    _ui_ysfApplySettings();
#endif
#ifdef CONFIG_APRS
    aprs_setFrequency(state.settings.aprsFreq);
#endif
    *sync_rtx = true;
}

/* A mode asked for from outside the UI (ui_requestMode()), -1 for none */
static volatile int16_t requestedMode = -1;

bool ui_requestMode(uint8_t mode)
{
    size_t i = 0;
    while((i < UI_MODE_COUNT) && (uiModes[i] != mode))
        i++;
    if(i == UI_MODE_COUNT)
        return false;

    requestedMode = mode;
    ui_pushEvent(EVENT_STATUS, 0);
    return true;
}

uint8_t ui_modesBuiltIn(uint8_t *modes, uint8_t max)
{
    uint8_t n = 0;
    for(size_t i = 0; (i < UI_MODE_COUNT) && (n < max); i++)
        modes[n++] = uiModes[i];
    return n;
}

static void _ui_chEntryCancel(void);

/**
 * The mode asked for with ui_requestMode(), as a long 5 would change it,
 * from the main screen. Not while transmitting: the request is dropped.
 */
static void _ui_takeModeRequest(bool txOngoing, bool *sync_rtx)
{
    int16_t mode = requestedMode;
    if(mode < 0)
        return;
    requestedMode = -1;
    if(txOngoing || (rtx_getCurrentStatus().opStatus == TX))
        return;
    if((state.ui_screen != MAIN_VFO) && (state.ui_screen != MAIN_MEM))
    {
        state.ui_screen = (ui_state.last_main_state == MAIN_MEM) ? MAIN_MEM
                                                                 : MAIN_VFO;
        ui_state.edit_mode = false;
        macro_menu = false;
        state.txDisable = false;
    }
    _ui_chEntryCancel();
    #ifdef CONFIG_SCAN
    _ui_scanStop();
    #endif
    if(state.channel.mode != (uint8_t)mode)
        _ui_setMode((uint8_t)mode, sync_rtx, vp_getVoiceLevelQueueFlags());
}

/**
 * @return true for a long press of 5 on its own, which changes the mode.
 */
static bool _ui_isModeKey(kbd_msg_t msg)
{
    return msg.long_press && (msg.keys == KEY_5);
}

/* Typing a memory channel number: jump after this long without a key */
#define CH_ENTRY_TIMEOUT_MS 2000
/* Digits of a memory channel number */
#define CH_ENTRY_MAX_DIGITS 4

/*
 * Number key pressed in memory mode: typed when released, so that holding
 * it for its function does not type it first.
 */
static keyboard_t memPendingKey;

static void _ui_chEntryCancel(void)
{
    ui_state.ch_entry = 0;
    ui_state.ch_entry_digits = 0;
}

/**
 * Jump to the memory channel typed, if there is one with that number.
 */
static void _ui_chEntryConfirm(bool *sync_rtx)
{
    uint16_t number = ui_state.ch_entry;

    _ui_chEntryCancel();
    if(number == 0)
        return;

    // The number among the channels of the mode in use, as shown
    int32_t idx = _ui_indexOfNumber(number, state.channel.mode);
    if(idx < 0)
        return;
    if((_ui_fsm_loadChannel((int16_t)idx, sync_rtx) != -1)
       && (state.channel_index == idx))
    {
        vp_announceChannelName(&state.channel, state.channel_number,
                               vp_getVoiceLevelQueueFlags());
    }
}

static void _ui_chEntryDigit(uint8_t digit, bool *sync_rtx)
{
    // No channel 0
    if((ui_state.ch_entry_digits == 0) && (digit == 0))
        return;

    ui_state.ch_entry = ui_state.ch_entry * 10 + digit;
    ui_state.ch_entry_digits++;
    ui_state.ch_entry_tick = getTick();
    vp_flush();
    vp_queueInteger(digit);
    vp_play();

    if(ui_state.ch_entry_digits >= CH_ENTRY_MAX_DIGITS)
        _ui_chEntryConfirm(sync_rtx);
}

static void _ui_fsm_menuMacro(kbd_msg_t msg, bool *sync_rtx);

/**
 * Number keys in memory mode:
 * - short press, on release: type a channel number; Enter jumps to it, ESC
 *   cancels, and it jumps on its own after CH_ENTRY_TIMEOUT_MS;
 * - long press: the function of side key + that number.
 * In T mode 0 on its own stays the recent calls key, see _ui_tetraKeys().
 *
 * @return true if the key was used.
 */
static bool _ui_memNumberKeys(kbd_msg_t msg, bool *sync_rtx)
{
    bool typing = ui_state.ch_entry_digits > 0;

    // Released before its long press: type it
    if((memPendingKey != 0) && ((msg.keys & memPendingKey) == 0))
    {
        if((memPendingKey == KEY_0) && !typing)
        {
#ifdef CONFIG_P25
            if(state.channel.mode == OPMODE_P25)
            {
                memPendingKey = 0;
                ui_state.last_main_state = state.ui_screen;
                ui_state.menu_selected = 0;
                state.ui_screen = P25_RECENT;
                return true;
            }
#endif
#ifdef CONFIG_YSF
            if(state.channel.mode == OPMODE_YSF)
            {
                memPendingKey = 0;
                ui_state.last_main_state = state.ui_screen;
                ui_state.menu_selected = 0;
                state.ui_screen = YSF_RECENT;
                return true;
            }
#endif
#ifdef CONFIG_DSTAR
            if(state.channel.mode == OPMODE_DSTAR)
            {
                memPendingKey = 0;
                ui_state.last_main_state = state.ui_screen;
                ui_state.menu_selected = 0;
                state.ui_screen = DSTAR_RECENT;
                return true;
            }
#endif
#ifdef UI_CALL_HISTORY
            // 0 first, no channel number: the call history
            memPendingKey = 0;
            _ui_historyOpen();
            return true;
#endif
        }
        _ui_chEntryDigit(__builtin_ctz(memPendingKey), sync_rtx);
        memPendingKey = 0;
        typing = ui_state.ch_entry_digits > 0;
        if(msg.keys == 0)
            return true;
    }

    keyboard_t number = msg.keys & KBD_NUM_MASK;
    bool oneNumber = (number != 0) && (msg.keys == number)
                  && ((number & (number - 1)) == 0);

    if(!oneNumber)
    {
        if(typing && (msg.keys & KEY_ENTER))
        {
            _ui_chEntryConfirm(sync_rtx);
            return true;
        }
        if(typing && (msg.keys & KEY_ESC))
        {
            _ui_chEntryCancel();
            return true;
        }
        // Any other key gives up the number and does its own thing
        if(msg.keys != 0)
            _ui_chEntryCancel();
        return false;
    }

    uint8_t digit = input_getPressedNumber(msg);

    #ifdef CONFIG_TETRA
    if((digit == 0) && !typing && (state.channel.mode == OPMODE_TETRA))
        return false;
    #endif
    #ifdef CONFIG_SCAN
    // Long 0: scan (FM, M17, DMR, NXDN); once a number is started, still a
    // digit
    if((digit == 0) && !typing && msg.long_press
       && (state.channel.mode != OPMODE_TETRA))
    {
        memPendingKey = 0;
        _ui_scanStart(sync_rtx);
        return true;
    }
    #endif
    if(msg.long_press)
    {
        memPendingKey = 0;
        if(digit == 0)
        {
            _ui_chEntryDigit(0, sync_rtx);
            return true;
        }
        _ui_chEntryCancel();
        _ui_fsm_menuMacro(msg, sync_rtx);
        return true;
    }

    memPendingKey = number;
    return true;
}

#ifdef CONFIG_UI_FM_SCREEN
/* VFO screen: a number pressed, typed when let go before its long press */
static keyboard_t vfoPendingKey;

/** Start typing a frequency in the VFO, with its first digit */
static void _ui_vfoStartInput(uint8_t digit)
{
    state.ui_screen = MAIN_VFO_INPUT;
    ui_state.input_position = 1;
    ui_state.input_set = SET_RX;
    vp_announceInputReceiveOrTransmit(false, vpqInit);
    vp_queueInteger(digit);
    vp_play();
    ui_state.new_tx_frequency = 0;
    ui_state.input_number = digit;
    ui_state.new_rx_frequency = _ui_freq_add_digit(0, ui_state.input_position,
                                                   digit);
}

/**
 * Number keys on the VFO screen: a short press starts typing a frequency
 * when let go; a long one does its shortcut (long 0 in FM: scan) and types
 * nothing, so holding 5 to change mode does not show a frequency typed.
 *
 * @return true if the key was used.
 */
static bool _ui_vfoNumberKeys(kbd_msg_t msg, bool *sync_rtx)
{
    if((vfoPendingKey != 0) && ((msg.keys & vfoPendingKey) == 0))
    {
        uint8_t digit = (uint8_t)__builtin_ctz(vfoPendingKey);
        vfoPendingKey = 0;
#ifdef UI_CALL_HISTORY
        // 0 does not start a frequency: the call history
        if(digit == 0)
        {
            _ui_historyOpen();
            return true;
        }
#endif
        _ui_vfoStartInput(digit);
        if(msg.keys == 0)
            return true;
    }

    keyboard_t number = msg.keys & KBD_NUM_MASK;
    bool oneNumber = (number != 0) && (msg.keys == number)
                  && ((number & (number - 1)) == 0);
    if(!oneNumber)
    {
        if(msg.keys != 0)
            vfoPendingKey = 0;
        return false;
    }

    uint8_t digit = input_getPressedNumber(msg);
    #ifdef CONFIG_TETRA
    // In T mode 0 is the recent calls key (_ui_tetraKeys())
    if((digit == 0) && (state.channel.mode == OPMODE_TETRA))
        return false;
    #endif

    if(msg.long_press)
    {
        vfoPendingKey = 0;
        #ifdef CONFIG_SCAN
        if((digit == 0) && (state.channel.mode == OPMODE_FM))
        {
            _ui_scanStart(sync_rtx);
            return true;
        }
        #endif
        _ui_fsm_menuMacro(msg, sync_rtx);
        return true;
    }

    vfoPendingKey = number;
    return true;
}
#endif

static void _ui_fsm_menuMacro(kbd_msg_t msg, bool *sync_rtx)
{
    // If there is no keyboard left and right select the menu entry to edit
#if defined(CONFIG_UI_NO_KEYBOARD)
    if (msg.keys & KNOB_LEFT)
    {
        ui_state.macro_menu_selected--;
        ui_state.macro_menu_selected += 9;
        ui_state.macro_menu_selected %= 9;
    }
    if (msg.keys & KNOB_RIGHT)
    {
        ui_state.macro_menu_selected++;
        ui_state.macro_menu_selected %= 9;
    }
    if ((msg.keys & KEY_ENTER) && !msg.long_press)
        ui_state.input_number = ui_state.macro_menu_selected + 1;
    else
        ui_state.input_number = 0;
#else // CONFIG_UI_NO_KEYBOARD
    ui_state.input_number = input_getPressedNumber(msg);
#endif // CONFIG_UI_NO_KEYBOARD
    // CTCSS Encode/Decode Selection
    enum vpQueueFlags queueFlags = vp_getVoiceLevelQueueFlags();

    switch(ui_state.input_number)
    {
        case 1:
            if(state.channel.mode == OPMODE_FM)
            {
                _ui_handleToneSelectScroll(true);
                *sync_rtx                 = true;
                vp_announceCTCSS(
                    state.channel.fm.rxToneEn, state.channel.fm.rxTone,
                    state.channel.fm.txToneEn, state.channel.fm.txTone,
                    queueFlags | vpqIncludeDescriptions);
            }
            break;
        case 2:
            if (state.channel.mode == OPMODE_FM)
            {
                if (state.channel.fm.txTone == 0)
                {
                    state.channel.fm.txTone = CTCSS_FREQ_NUM-1;
                }
                else
                {
                    state.channel.fm.txTone--;
                }

                state.channel.fm.txTone %= CTCSS_FREQ_NUM;
                state.channel.fm.rxTone = state.channel.fm.txTone;
                *sync_rtx = true;
                vp_announceCTCSS(state.channel.fm.rxToneEn,
                                 state.channel.fm.rxTone,
                                 state.channel.fm.txToneEn,
                                 state.channel.fm.txTone,
                                 queueFlags);
            }
            break;

        case 3:
            if(state.channel.mode == OPMODE_FM)
            {
                state.channel.fm.txTone++;
                state.channel.fm.txTone %= CTCSS_FREQ_NUM;
                state.channel.fm.rxTone = state.channel.fm.txTone;
                *sync_rtx = true;
                vp_announceCTCSS(state.channel.fm.rxToneEn,
                                 state.channel.fm.rxTone,
                                 state.channel.fm.txToneEn,
                                 state.channel.fm.txTone,
                                 queueFlags |vpqIncludeDescriptions);
            }
            break;
        case 4:
            if(state.channel.mode == OPMODE_FM)
            {
                state.channel.bandwidth++;
                state.channel.bandwidth %= 2;
                *sync_rtx = true;
                vp_announceBandwidth(state.channel.bandwidth, queueFlags);
            }
#ifdef CONFIG_DMR_RX
            // DMR: the timeslot shown (both, then TS1, TS2), as #
            else if(state.channel.mode == OPMODE_DMR)
                _ui_changeDmrSetting(DMR_TIMESLOT, 1);
#endif
            break;
        case 5:
            _ui_cycleMode(sync_rtx, queueFlags);
            break;
        case 6:

            switch(state.channel.power)
            {
                case 1000:
                    state.channel.power = 2500;
                    break;

                case 2500:
                    state.channel.power = 5000;
                    break;

                default:
                    state.channel.power = 1000;
            }

            *sync_rtx = true;
            vp_announcePower(state.channel.power, queueFlags);
            break;
#ifdef CONFIG_SCREEN_BRIGHTNESS
        case 7:
            _ui_changeBrightness(-5);
            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                   state.settings.brightness);
            break;
        case 8:
            _ui_changeBrightness(+5);
            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                   state.settings.brightness);
            break;
#endif
        case 9:
            if (!ui_state.input_locked)
                ui_state.input_locked = true;
            else
                ui_state.input_locked = false;
            break;
    }

#ifdef CONFIG_SPECTRUM
    // Side key + 0 in FM: the spectrum view
    bool mainScreen = (state.ui_screen == MAIN_VFO)
                   || (state.ui_screen == MAIN_MEM);
    if((msg.keys & KEY_0) && !msg.long_press && mainScreen
       && (state.channel.mode == OPMODE_FM))
    {
        macro_latched = false;
        macro_menu = false;
        _ui_spectrumOpen(sync_rtx);
        return;
    }
#endif
#ifdef CONFIG_TETRA_LOG
    // Side key + 0: send the stored TETRA log over the cable
    if((msg.keys & KEY_0) && !msg.long_press)
        tetraLog_requestHistory();
#endif

#if defined(PLATFORM_TTWRPLUS)
    if(msg.keys & KEY_VOLDOWN)
#else
    if(msg.keys & KEY_LEFT || msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
#endif // PLATFORM_TTWRPLUS
    {
#ifdef CONFIG_KNOB_ABSOLUTE // If the radio has an absolute position knob
        state.settings.sqlLevel = platform_getChSelector() - 1;
#endif // CONFIG_KNOB_ABSOLUTE
        if(state.settings.sqlLevel > 0)
        {
            state.settings.sqlLevel -= 1;
            *sync_rtx = true;
#ifdef CONFIG_SPECTRUM
            if(state.ui_screen == SPECTRUM)
                spectrum_hold(300);
#endif
            vp_announceSquelch(state.settings.sqlLevel, queueFlags);
        }
    }

#if defined(PLATFORM_TTWRPLUS)
    else if(msg.keys & KEY_VOLUP)
#else
    else if(msg.keys & KEY_RIGHT || msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
#endif // PLATFORM_TTWRPLUS
    {
#ifdef CONFIG_KNOB_ABSOLUTE
        state.settings.sqlLevel = platform_getChSelector() - 1;
#endif
        if(state.settings.sqlLevel < 15)
        {
            state.settings.sqlLevel += 1;
            *sync_rtx = true;
#ifdef CONFIG_SPECTRUM
            if(state.ui_screen == SPECTRUM)
                spectrum_hold(300);
#endif
            vp_announceSquelch(state.settings.sqlLevel, queueFlags);
        }
    }
}

static void _ui_menuUp(uint8_t menu_entries)
{
    if(ui_state.menu_selected > 0)
        ui_state.menu_selected -= 1;
    else
        ui_state.menu_selected = menu_entries - 1;
    vp_playMenuBeepIfNeeded(ui_state.menu_selected==0);
}

static void _ui_menuDown(uint8_t menu_entries)
{
    if(ui_state.menu_selected < menu_entries - 1)
        ui_state.menu_selected += 1;
    else
        ui_state.menu_selected = 0;
    vp_playMenuBeepIfNeeded(ui_state.menu_selected==0);
}

/* Last selection on each screen, for going back to the item left from */
static uint8_t menuSelOfScreen[SELF_TEST + 1];

static void _ui_menuBack(uint8_t prev_state)
{
    if(ui_state.edit_mode)
    {
        ui_state.edit_mode = false;
    }
    else
    {
        // Return to previous menu
        state.ui_screen = prev_state;
        // On the item it was left from; the main screens start over
        ui_state.menu_selected = 0;
        if((prev_state <= SELF_TEST) && (prev_state != MAIN_VFO)
           && (prev_state != MAIN_MEM))
            ui_state.menu_selected = menuSelOfScreen[prev_state];
        vp_playMenuBeepIfNeeded(true);
    }
}

static void _ui_textInputReset(char *buf, size_t bufSize)
{
    ui_state.input_number = 0;
    ui_state.input_position = 0;
    ui_state.input_set = 0;
    ui_state.last_keypress = 0;
    memset(buf, 0, bufSize);
    buf[0] = '_';
}

static void _ui_textInputKeypad(char *buf, uint8_t max_len, kbd_msg_t msg,
                         bool callsign)
{
    long long now = getTick();
    // Get currently pressed number key
    uint8_t num_key = input_getPressedChar(msg);

    bool key_timeout = ((now - ui_state.last_keypress) >= input_longPressTimeout);
    bool same_key = ui_state.input_number == num_key;
    // Get number of symbols related to currently pressed key
    uint8_t num_symbols = 0;
    if(callsign)
    {
        num_symbols = strlen(symbols_ITU_T_E161_callsign[num_key]);
        if(num_symbols == 0)
            return;
    }
    else
        num_symbols = strlen(symbols_ITU_T_E161[num_key]);

    // Return if max length is reached or finished editing last character
    if((ui_state.input_position >= max_len) || ((ui_state.input_position == (max_len-1)) && (key_timeout || !same_key)))
        return;

    // Skip keypad logic for first keypress
    if(ui_state.last_keypress != 0)
    {
        // Same key pressed and timeout not expired: cycle over chars of current key
        if(same_key && !key_timeout)
        {
            ui_state.input_set = (ui_state.input_set + 1) % num_symbols;
        }
        // Different key pressed: save current char and change key
        else
        {
            ui_state.input_position += 1;
            ui_state.input_set = 0;
        }
    }
    // Show current character on buffer
    if(callsign)
        buf[ui_state.input_position] = symbols_ITU_T_E161_callsign[num_key][ui_state.input_set];
    else
    {
        buf[ui_state.input_position] = symbols_ITU_T_E161[num_key][ui_state.input_set];
    }
    // Announce the character
    vp_announceInputChar(buf[ui_state.input_position]);
    // Update reference values
    ui_state.input_number = num_key;
    ui_state.last_keypress = now;
}

static void _ui_textInputConfirm(char *buf)
{
    buf[ui_state.input_position + 1] = '\0';
}

static void _ui_textInputDel(char *buf)
{
    // announce the char about to be backspaced.
    // Note this assumes editing callsign.
    // If we edit a different buffer which allows the underline char, we may
    // not want to exclude it, but when editing callsign, we do not want to say
    // underline since it means the field is empty.
    if(buf[ui_state.input_position]
    && buf[ui_state.input_position]!='_')
        vp_announceInputChar(buf[ui_state.input_position]);

    buf[ui_state.input_position] = '\0';
    // Move back input cursor
    if(ui_state.input_position > 0)
    {
        ui_state.input_position--;
    // If we deleted the initial character, reset starting condition
    }
    else
        ui_state.last_keypress = 0;
    ui_state.input_set = 0;
}

static void _ui_numberInputKeypad(uint32_t *num, kbd_msg_t msg)
{
    long long now = getTick();

#ifdef CONFIG_UI_NO_KEYBOARD
    // If knob is turned, increment or Decrement
    if (msg.keys & KNOB_LEFT)
    {
        *num = *num + 1;
        if (*num % 10 == 0)
            *num = *num - 10;
    }

    if (msg.keys & KNOB_RIGHT)
    {
        if (*num == 0)
            *num = 9;
        else
        {
            *num = *num - 1;
            if (*num % 10 == 9)
                *num = *num + 10;
        }
    }

    // If enter is pressed, advance to the next digit
    if (msg.keys & KEY_ENTER)
    {
        uint32_t tmp = 0;
        if (!__builtin_mul_overflow(*num, 10, &tmp))
            *num = tmp;
    }

    // Announce the character
    vp_announceInputChar('0' + *num % 10);

    // Update reference values
    ui_state.input_number = *num % 10;
#else
    // Get currently pressed number key
    uint8_t num_key = input_getPressedNumber(msg);

    uint32_t tmp = 0;

    // Add a another digit onto the offset only if
    // it won't cause an overflow
    if (__builtin_mul_overflow(*num, 10, &tmp) ||
        __builtin_add_overflow(tmp, num_key, &tmp))
        return;

    *num = tmp;

    // Announce the character
    vp_announceInputChar('0' + num_key);

    // Update reference values
    ui_state.input_number = num_key;
#endif

    ui_state.last_keypress = now;
}

static void _ui_numberInputDel(uint32_t *num)
{
    // announce the digit about to be backspaced.
    vp_announceInputChar('0' + *num % 10);

    // Move back input cursor
    if(ui_state.input_position > 0)
        ui_state.input_position--;
    else
        ui_state.last_keypress = 0;

    ui_state.input_set = 0;
}

void ui_init()
{
    last_event_tick = getTick();
    redraw_needed = true;
    _ui_calculateLayout(&layout);
    layout_ready = true;
    // Initialize struct ui_state to all zeroes
    // This syntax is called compound literal
    // https://stackoverflow.com/questions/6891720/initialize-reset-struct-to-zero-null
    ui_state = (const struct ui_state_t){ 0 };
#ifdef CONFIG_SPECTRUM
    // Spectrum view: the zoom it starts on, pans of 100 kHz
    ui_state.spec_zoom = SPECTRUM_ZOOM_START;
    ui_state.spec_step_index = n_freq_steps - 1;
#endif

#ifdef CONFIG_TETRA
    // TETRA settings, and the talkgroup filter of the last power off
    _ui_tetraApplySettings();
    if (!state.settings.tetraFilterReset
        && state.settings.tetraFilter < tetraIds_filterCount()) {
        for (uint8_t i = 0; i < state.settings.tetraFilter; i++)
            tetraIds_stepFilter(1);
    }
#endif
#ifdef UI_MEMORY_BY_MODE
    _ui_checkStartChannel();
#endif
#ifdef CONFIG_DMR_RX
    _ui_dmrApplySettings();
#endif
#ifdef CONFIG_NXDN_RX
    _ui_nxdnApplySettings();
#endif
#ifdef CONFIG_P25
    _ui_p25ApplySettings();
#endif
#ifdef CONFIG_YSF
    _ui_ysfApplySettings();
#endif
#ifdef CONFIG_APRS
    aprs_setFrequency(state.settings.aprsFreq);
#endif

    // Turned off on a memory channel: start on it again, the VFO kept
    state.vfo_channel = state.channel;
    if(state.settings.memChannel != 0)
    {
        bool sync = false;
        if(_ui_fsm_loadChannel((int16_t)(state.settings.memChannel - 1),
                               &sync) != -1)
        {
            state.ui_screen = MAIN_MEM;
            ui_state.last_main_state = MAIN_MEM;
        }
        else
        {
            // Not in the channel list any more
            state.settings.memChannel = 0;
        }
    }
}

void ui_drawSplashScreen()
{
    gfx_clearScreen();

    #if CONFIG_SCREEN_HEIGHT > 64
    static const point_t    logo_orig = {0, (CONFIG_SCREEN_HEIGHT / 2) - 6};
    static const point_t    call_orig = {0, CONFIG_SCREEN_HEIGHT - 8};
    static const fontSize_t logo_font = FONT_SIZE_12PT;
    static const fontSize_t call_font = FONT_SIZE_8PT;
    #else
    static const point_t    logo_orig = {0, 19};
    static const point_t    call_orig = {0, CONFIG_SCREEN_HEIGHT - 8};
    static const fontSize_t logo_font = FONT_SIZE_8PT;
    static const fontSize_t call_font = FONT_SIZE_6PT;
    #endif

    #ifdef CONFIG_SPLASH_LOGO
    // A radio's own start screen (hwconfig.h)
    gfx_print(logo_orig, logo_font, TEXT_ALIGN_CENTER, yellow_fab413, CONFIG_SPLASH_LOGO);
    gfx_print(call_orig, call_font, TEXT_ALIGN_CENTER, color_white, CONFIG_SPLASH_LINE);
    #else
    gfx_print(logo_orig, logo_font, TEXT_ALIGN_CENTER, yellow_fab413, "O P N\nR T X");
    gfx_print(call_orig, call_font, TEXT_ALIGN_CENTER, color_white, state.settings.callsign);
    #endif

    vp_announceSplashScreen();
}

/**
 * The memory channel in use, kept with the settings, so that the radio
 * starts on it again (ui_init()); 0 in VFO mode. Only on the main screens:
 * a menu keeps what was there.
 */
static void _ui_rememberMemory(void)
{
    uint16_t want;
    if(state.ui_screen == MAIN_MEM)
        want = (uint16_t)(state.channel_index + 1);
    else if(state.ui_screen == MAIN_VFO)
        want = 0;
    else
        return;
    if(state.settings.memChannel != want)
        state.settings.memChannel = want;
}

void ui_saveState()
{
    _ui_rememberMemory();
    last_state = state;
}

#ifdef CONFIG_GPS
static uint16_t priorGPSSpeed = 0;
static int16_t  priorGPSAltitude = 0;
static int16_t  priorGPSDirection = 500; // impossible value init.
static uint8_t  priorGPSFixQuality= 0;
static uint8_t  priorGPSFixType = 0;
static uint8_t  priorSatellitesInView = 0;
static uint32_t vpGPSLastUpdate = 0;

static enum vpGPSInfoFlags GetGPSDirectionOrSpeedChanged()
{
    if (!state.settings.gps_enabled)
        return vpGPSNone;

    uint32_t now = getTick();
    if (now - vpGPSLastUpdate < 8000)
        return vpGPSNone;

    enum vpGPSInfoFlags whatChanged = vpGPSNone;

    if (state.gps_data.fix_quality != priorGPSFixQuality)
    {
        whatChanged |= vpGPSFixQuality;
        priorGPSFixQuality= state.gps_data.fix_quality;
    }

    if (state.gps_data.fix_type != priorGPSFixType)
    {
        whatChanged |= vpGPSFixType;
        priorGPSFixType = state.gps_data.fix_type;
    }

    if (state.gps_data.speed != priorGPSSpeed)
    {
        whatChanged |= vpGPSSpeed;
        priorGPSSpeed = state.gps_data.speed;
    }

    if (state.gps_data.altitude != priorGPSAltitude)
    {
        whatChanged |= vpGPSAltitude;
        priorGPSAltitude = state.gps_data.altitude;
    }

    if (state.gps_data.tmg_true != priorGPSDirection)
    {
        whatChanged |= vpGPSDirection;
        priorGPSDirection = state.gps_data.tmg_true;
    }

    if (state.gps_data.satellites_in_view != priorSatellitesInView)
    {
        whatChanged |= vpGPSSatCount;
        priorSatellitesInView = state.gps_data.satellites_in_view;
    }

    if (whatChanged)
        vpGPSLastUpdate=now;

    return whatChanged;
}
#endif // CONFIG_GPS

#ifdef CONFIG_MEMCH
/* On-radio Channel Editor (Menu > Channel edit) */
channel_t ui_chedit_ch;

static uint8_t _ui_cheditBuildFields(uint8_t out[12])
{
    uint8_t n = 0;
    out[n++] = CHEDIT_F_NAME;
    out[n++] = CHEDIT_F_MODE;
    out[n++] = CHEDIT_F_RX_FREQ;
    out[n++] = CHEDIT_F_TX_FREQ;
    out[n++] = CHEDIT_F_WIDTH;
    out[n++] = CHEDIT_F_POWER;
    out[n++] = CHEDIT_F_RX_ONLY;
    switch(ui_chedit_ch.mode)
    {
        case OPMODE_FM:
            out[n++] = CHEDIT_F_FM_RX_TONE;
            out[n++] = CHEDIT_F_FM_TX_TONE;
            break;
        case OPMODE_DMR:
            out[n++] = CHEDIT_F_DMR_CC;
            out[n++] = CHEDIT_F_DMR_SLOT;
            break;
        case OPMODE_P25:
            out[n++] = CHEDIT_F_P25_NAC;
            break;
        case OPMODE_YSF:
            out[n++] = CHEDIT_F_YSF_DGID;
            break;
        case OPMODE_M17:
            out[n++] = CHEDIT_F_M17_CAN;
            break;
        default:
            break;
    }
    out[n++] = CHEDIT_F_SAVE;
    return n;
}

uint8_t _ui_cheditFormCount(void)
{
    uint8_t fields[12];
    return _ui_cheditBuildFields(fields);
}

uint8_t _ui_cheditFormField(uint8_t row)
{
    uint8_t fields[12];
    uint8_t n = _ui_cheditBuildFields(fields);
    return (row < n) ? fields[row] : CHEDIT_F_SAVE;
}

static void _ui_cheditSetStatus(const char *msg, int slot)
{
    if(slot >= 0)
        snprintf(ui_state.chedit_status, sizeof(ui_state.chedit_status),
                 "%s M%d", msg, slot + 1);
    else
        snprintf(ui_state.chedit_status, sizeof(ui_state.chedit_status),
                 "%s", msg);
    ui_state.chedit_status_tick = getTick();
}

static void _ui_cheditStepTone(bool tx, int step)
{
    uint16_t count = _ui_tonePickCount();
    uint16_t pos = tx
        ? _ui_tonePickPos(ui_chedit_ch.fm.txToneEn != 0,
                          ui_chedit_ch.fm.txTone,
                          ui_chedit_ch.txDcs != 0,
                          ui_chedit_ch.txDcsInv != 0)
        : _ui_tonePickPos(ui_chedit_ch.fm.rxToneEn != 0,
                          ui_chedit_ch.fm.rxTone,
                          ui_chedit_ch.rxDcs != 0,
                          ui_chedit_ch.rxDcsInv != 0);
    pos = (uint16_t)((pos + count + step) % count);
    bool en = false, dcs = false, inv = false;
    uint8_t idx = 0;
    _ui_tonePickGet(pos, &en, &idx, &dcs, &inv);
    if(tx)
    {
        ui_chedit_ch.fm.txToneEn = en ? 1 : 0;
        ui_chedit_ch.fm.txTone = idx;
        ui_chedit_ch.txDcs = dcs ? 1 : 0;
        ui_chedit_ch.txDcsInv = inv ? 1 : 0;
    }
    else
    {
        ui_chedit_ch.fm.rxToneEn = en ? 1 : 0;
        ui_chedit_ch.fm.rxTone = idx;
        ui_chedit_ch.rxDcs = dcs ? 1 : 0;
        ui_chedit_ch.rxDcsInv = inv ? 1 : 0;
    }
}

static void _ui_cheditStepField(uint8_t field, int step)
{
    switch(field)
    {
        case CHEDIT_F_MODE:
        {
            uint8_t modes[10];
            uint8_t n = ui_modesBuiltIn(modes, 10);
            if(n == 0)
                return;
            uint8_t cur = 0;
            for(uint8_t i = 0; i < n; i++)
                if(modes[i] == ui_chedit_ch.mode)
                    cur = i;
            uint8_t next = modes[(cur + n + step) % n];
            if(next != ui_chedit_ch.mode)
            {
                ui_chedit_ch.mode = next;
                ui_chedit_ch.rxDcs = 0;
                ui_chedit_ch.txDcs = 0;
                ui_chedit_ch.rxDcsInv = 0;
                ui_chedit_ch.txDcsInv = 0;
                memset(&ui_chedit_ch.m17, 0, sizeof(ui_chedit_ch.m17));
                if(next == OPMODE_DMR)
                {
                    ui_chedit_ch.dmr.rxColorCode = 1;
                    ui_chedit_ch.dmr.txColorCode = 1;
                    ui_chedit_ch.dmr.dmr_timeslot = 1;
                }
                else if(next == OPMODE_P25)
                {
                    ui_chedit_ch.p25.rxNac = 0;
                    ui_chedit_ch.p25.flags = 0;
                    ui_chedit_ch.p25.siteIdx = 0xFF;
                }
            }
            break;
        }
        case CHEDIT_F_WIDTH:
            ui_chedit_ch.bandwidth =
                (ui_chedit_ch.bandwidth == BW_25) ? BW_12_5 : BW_25;
            break;
        case CHEDIT_F_POWER:
            ui_chedit_ch.power = (ui_chedit_ch.power >= 3000U) ? 1000U : 5000U;
            break;
        case CHEDIT_F_RX_ONLY:
            ui_chedit_ch.rx_only = ui_chedit_ch.rx_only ? 0 : 1;
            break;
        case CHEDIT_F_FM_RX_TONE:
            _ui_cheditStepTone(false, step);
            break;
        case CHEDIT_F_FM_TX_TONE:
            _ui_cheditStepTone(true, step);
            break;
        case CHEDIT_F_DMR_CC:
        {
            uint8_t cc = (uint8_t)((ui_chedit_ch.dmr.rxColorCode + 16 + step) % 16);
            ui_chedit_ch.dmr.rxColorCode = cc;
            ui_chedit_ch.dmr.txColorCode = cc;
            break;
        }
        case CHEDIT_F_DMR_SLOT:
            ui_chedit_ch.dmr.dmr_timeslot =
                (ui_chedit_ch.dmr.dmr_timeslot == 2) ? 1 : 2;
            break;
        case CHEDIT_F_P25_NAC:
        {
            static const uint16_t nacs[] = {
                0, 0x293 + 1, 0xF7E + 1, 0xF7F + 1, 0x001 + 1,
                0x100 + 1, 0x200 + 1, 0x300 + 1, 0x400 + 1, 0x500 + 1
            };
            const int n = (int)(sizeof(nacs) / sizeof(nacs[0]));
            int idx = 0;
            uint16_t cur = ui_chedit_ch.p25.rxNac;
            for(int i = 0; i < n; i++)
                if(nacs[i] == cur)
                    idx = i;
            idx = (idx + n + step) % n;
            ui_chedit_ch.p25.rxNac = nacs[idx];
            break;
        }
        case CHEDIT_F_YSF_DGID:
            ui_chedit_ch.ysf.rxDgId =
                (uint8_t)((ui_chedit_ch.ysf.rxDgId + 100 + step) % 100);
            break;
        case CHEDIT_F_M17_CAN:
        {
            uint8_t can = (uint8_t)((ui_chedit_ch.m17.rxCan + 16 + step) % 16);
            ui_chedit_ch.m17.rxCan = can;
            ui_chedit_ch.m17.txCan = can;
            break;
        }
        default:
            break;
    }
}

static void _ui_cheditListKeys(kbd_msg_t msg)
{
    if(msg.long_press)
        return;
    if(msg.keys & (KEY_UP | KNOB_LEFT))
    {
        ui_state.chedit_slot =
            (ui_state.chedit_slot == 0) ? (uint8_t)(MEMCH_SLOTS - 1)
                                        : (uint8_t)(ui_state.chedit_slot - 1);
    }
    else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
    {
        ui_state.chedit_slot = (uint8_t)((ui_state.chedit_slot + 1) % MEMCH_SLOTS);
    }
    else if(msg.keys & KEY_ENTER)
    {
        ui_state.chedit_action = 0;
        ui_state.chedit_delete_armed = false;
        state.ui_screen = CHEDIT_ACTION;
    }
    else if(msg.keys & KEY_ESC)
    {
        _ui_menuBack(MENU_TOP);
    }
}

static void _ui_cheditActionKeys(kbd_msg_t msg, bool *sync_rtx)
{
    if(msg.long_press)
        return;
    uint8_t slot = ui_state.chedit_slot;
    bool used = memch_used(slot);
    uint8_t count = used ? CHEDIT_ACT_NUM : 2;

    if(msg.keys & (KEY_UP | KNOB_LEFT))
    {
        ui_state.chedit_action =
            (ui_state.chedit_action == 0) ? (uint8_t)(count - 1)
                                          : (uint8_t)(ui_state.chedit_action - 1);
        ui_state.chedit_delete_armed = false;
    }
    else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
    {
        ui_state.chedit_action =
            (uint8_t)((ui_state.chedit_action + 1) % count);
        ui_state.chedit_delete_armed = false;
    }
    else if(msg.keys & KEY_ESC)
    {
        ui_state.chedit_delete_armed = false;
        state.ui_screen = CHEDIT_LIST;
    }
    else if(msg.keys & KEY_ENTER)
    {
        switch(ui_state.chedit_action)
        {
            case CHEDIT_ACT_EDIT:
                if(!memch_read(slot, &ui_chedit_ch))
                {
                    ui_chedit_ch = state.channel;
                    if(ui_chedit_ch.name[0] == '\0')
                        snprintf(ui_chedit_ch.name, sizeof(ui_chedit_ch.name),
                                 "M%u", (unsigned)(slot + 1));
                }
                ui_state.chedit_row = 0;
                ui_state.edit_mode = false;
                ui_state.chedit_naming = false;
                state.ui_screen = CHEDIT_FORM;
                break;

            case CHEDIT_ACT_SAVE_VFO:
#ifdef CONFIG_CHEDITS
                chedits_cancelSaved(slot);
                editedIndex = -1;
#endif
                if(memch_save(slot, &state.channel) == 0)
                    _ui_cheditSetStatus("Saved", (int)slot);
                else
                    _ui_cheditSetStatus("Write failed", -1);
                state.ui_screen = CHEDIT_LIST;
                break;

            case CHEDIT_ACT_GOTO:
                if(used)
                {
                    if(ui_state.last_main_state == MAIN_VFO)
                    {
                        state.vfo_channel = state.channel;
#ifdef UI_MEMORY_BY_MODE
                        if(state.channel.mode < ARRAY_SIZE(vfoOfMode))
                        {
                            vfoOfMode[state.channel.mode] = state.channel;
                            vfoOfModeSet[state.channel.mode] = true;
                        }
#endif
                    }
                    uint16_t n = 0;
                    for(uint8_t s = 0; s < slot; s++)
                        if(memch_used(s))
                            n++;
                    int base = 0;
#ifdef CONFIG_CHLIST
                    base = (int)chlist_channelCount();
#endif
                    if(_ui_fsm_loadChannel((int16_t)(base + n), sync_rtx) != -1)
                    {
                        ui_state.last_main_state = MAIN_MEM;
                        state.ui_screen = MAIN_MEM;
                    }
                    else
                    {
                        channel_t tmp;
                        if(memch_read(slot, &tmp) && _ui_channel_valid(&tmp))
                        {
                            state.channel = tmp;
                            state.vfo_channel = state.channel;
#ifdef CONFIG_P25
                            if(state.channel.mode == OPMODE_P25)
                                _ui_p25ApplySettings();
#endif
#ifdef CONFIG_YSF
                            if(state.channel.mode == OPMODE_YSF)
                                _ui_ysfApplySettings();
#endif
                            ui_state.last_main_state = MAIN_VFO;
                            state.ui_screen = MAIN_VFO;
                            *sync_rtx = true;
                        }
                    }
                }
                break;

            case CHEDIT_ACT_DELETE:
                if(!used)
                    break;
                if(!ui_state.chedit_delete_armed)
                {
                    ui_state.chedit_delete_armed = true;
                    break;
                }
#ifdef CONFIG_CHEDITS
                chedits_cancelSaved(slot);
                editedIndex = -1;
#endif
                if(memch_delete(slot) == 0)
                    _ui_cheditSetStatus("Cleared", (int)slot);
                else
                    _ui_cheditSetStatus("Write failed", -1);
                ui_state.chedit_delete_armed = false;
                state.ui_screen = CHEDIT_LIST;
                break;
        }
    }
}

static void _ui_cheditFormKeys(kbd_msg_t msg)
{
    uint8_t slot = ui_state.chedit_slot;

    if(ui_state.chedit_naming)
    {
        if(msg.keys & KEY_ENTER)
        {
            _ui_textInputConfirm(ui_state.new_name);
            char *p = ui_state.new_name;
            if(p[0] == '_')
                p[0] = '\0';
            strncpy(ui_chedit_ch.name, p, sizeof(ui_chedit_ch.name) - 1);
            ui_chedit_ch.name[sizeof(ui_chedit_ch.name) - 1] = '\0';
            ui_state.chedit_naming = false;
        }
        else if(msg.keys & KEY_ESC)
        {
            ui_state.chedit_naming = false;
        }
        else if(msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT))
        {
            _ui_textInputDel(ui_state.new_name);
        }
        else if(input_isCharPressed(msg))
        {
            _ui_textInputKeypad(ui_state.new_name, MEMCH_NAME_LEN, msg, false);
        }
        return;
    }

    if(msg.long_press)
        return;

    uint8_t count = _ui_cheditFormCount();
    if(ui_state.chedit_row >= count)
        ui_state.chedit_row = (uint8_t)(count - 1);
    uint8_t field = _ui_cheditFormField(ui_state.chedit_row);

    if(ui_state.edit_mode && (field == CHEDIT_F_RX_FREQ))
    {
        uint32_t hz = ui_chedit_ch.rx_frequency;
        _ui_freqTypeKey(msg, &hz);
        ui_chedit_ch.rx_frequency = hz;
        return;
    }
    if(ui_state.edit_mode && (field == CHEDIT_F_TX_FREQ))
    {
        uint32_t hz = ui_chedit_ch.tx_frequency;
        _ui_freqTypeKey(msg, &hz);
        ui_chedit_ch.tx_frequency = hz;
        return;
    }
    if(ui_state.edit_mode)
    {
        if(msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT))
            _ui_cheditStepField(field, 1);
        else if(msg.keys & (KEY_DOWN | KEY_LEFT | KNOB_LEFT))
            _ui_cheditStepField(field, -1);
        else if(msg.keys & (KEY_ENTER | KEY_ESC))
            ui_state.edit_mode = false;
        return;
    }

    if(msg.keys & (KEY_UP | KNOB_LEFT))
    {
        ui_state.chedit_row =
            (ui_state.chedit_row == 0) ? (uint8_t)(count - 1)
                                       : (uint8_t)(ui_state.chedit_row - 1);
    }
    else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
    {
        ui_state.chedit_row = (uint8_t)((ui_state.chedit_row + 1) % count);
    }
    else if(msg.keys & KEY_ENTER)
    {
        if(field == CHEDIT_F_NAME)
        {
            _ui_textInputReset(ui_state.new_name, sizeof(ui_state.new_name));
            ui_state.chedit_naming = true;
        }
        else if(field == CHEDIT_F_SAVE)
        {
            if(!_ui_channel_valid(&ui_chedit_ch))
            {
                _ui_cheditSetStatus("Bad freq", -1);
            }
            else
            {
#ifdef CONFIG_CHEDITS
                chedits_cancelSaved(slot);
                editedIndex = -1;
#endif
                if(memch_save(slot, &ui_chedit_ch) == 0)
                    _ui_cheditSetStatus("Saved", (int)slot);
                else
                    _ui_cheditSetStatus("Write failed", -1);
            }
            state.ui_screen = CHEDIT_LIST;
        }
        else
        {
            ui_state.edit_mode = true;
            ui_state.input_position = 0;
            ui_state.new_rx_frequency = 0;
        }
    }
    else if(msg.keys & KEY_ESC)
    {
        state.ui_screen = CHEDIT_ACTION;
    }
}
#endif /* CONFIG_MEMCH */

#ifdef CONFIG_KEY_REPEAT
/**
 * The screens where up and down kept pressed repeat: menus and lists.
 */
static bool _ui_repeatScreen()
{
    switch (state.ui_screen)
    {
        case MENU_TOP:
        case MENU_BANK:
        case MENU_CHANNEL:
        case MENU_CONTACTS:
        case MENU_SETTINGS:
        case MENU_BACKUP_RESTORE:
        case MENU_INFO:
        case SETTINGS_TIMEDATE:
        case SETTINGS_DISPLAY:
        case SETTINGS_GPS:
        case SETTINGS_RADIO:
        case SETTINGS_REPEATER:
        case SETTINGS_M17:
        case SETTINGS_FM:
        case SETTINGS_ACCESSIBILITY:
        case SETTINGS_TETRA:
        case SETTINGS_MEMORY:
        case TONE_PICK:
        case TETRA_RECENT:
        case TETRA_FIELD_TEST:
        case TETRA_MESSAGES:
        case TETRA_ACTIVITY:
#ifdef CONFIG_DMR_RX
        case DMR_RECENT:
        case SETTINGS_DMR:
#endif
#ifdef CONFIG_P25
        case P25_RECENT:
        case SETTINGS_P25:
#endif
#ifdef CONFIG_YSF
        case YSF_RECENT:
        case SETTINGS_YSF:
#endif
#ifdef CONFIG_DSTAR
        case DSTAR_RECENT:
        case SETTINGS_DSTAR:
#endif
#ifdef CONFIG_APRS
        case APRS_MENU:
        case APRS_LIST:
        case APRS_DETAIL:
#endif
        case DW_MENU:
#ifdef CONFIG_SCAN
        case RANGE_SCAN_MENU:
#endif
#ifdef CONFIG_MEMCH
        case CHEDIT_LIST:
        case CHEDIT_ACTION:
        case CHEDIT_FORM:
#endif
#ifdef UI_CALL_HISTORY
        case CALLS_MENU:
#endif
#ifdef CONFIG_SPECTRUM
        case SPECTRUM:
#endif
            return true;
        default:
            return false;
    }
}
#endif

/* A number typed on a menu item that holds one (_ui_menuNumberKey) */
#define NUM_ENTRY_TIMEOUT_MS 2000
static uint32_t num_entry_value;
static long long num_entry_tick;
static uint8_t num_entry_screen;
static uint8_t num_entry_item;

/**
 * A screen timer from a number typed: the seconds shown (5 to 30), else
 * minutes (1 to 59), else seconds again (60 and up); the nearest timer
 * there is. 0 is off.
 */
static uint8_t _ui_timerFromTyped(uint32_t typed)
{
    if (typed == 0)
        return TIMER_OFF;
    long long ms = (typed < 60 && (typed % 5 != 0 || typed > 30))
                 ? typed * 60000LL : typed * 1000LL;
    uint8_t best = TIMER_5S;
    for (uint8_t t = TIMER_5S; t <= TIMER_1H; t++) {
        long long d = _ui_timerMs(t) - ms, bd = _ui_timerMs(best) - ms;
        if ((d < 0 ? -d : d) < (bd < 0 ? -bd : bd))
            best = t;
    }
    return best;
}

/** Transmit power from watts typed: the nearest level (1, 2.5 or 5 W) */
static uint32_t _ui_powerFromTyped(uint32_t watts)
{
    return (watts <= 1) ? 1000 : (watts <= 3) ? 2500 : 5000;
}

#ifdef CONFIG_VOX
/** VOX hang time from seconds typed: the nearest choice */
static uint8_t _ui_voxDelayFromTyped(uint32_t seconds)
{
    uint8_t best = 0;
    for (uint8_t d = 1; d < VOX_DELAYS; d++) {
        long a = (long)vox_hangMs(d) - (long)seconds * 1000;
        long b = (long)vox_hangMs(best) - (long)seconds * 1000;
        if ((a < 0 ? -a : a) < (b < 0 ? -b : b))
            best = d;
    }
    return best;
}
#endif

/**
 * The squelch level from a level typed in dBm, without its minus sign
 * (110 for -110 dBm): the nearest level; 0 is off.
 */
static uint8_t _ui_squelchFromTyped(uint32_t dbm)
{
    if (dbm == 0)
        return 0;
    uint8_t best = 1;
    for (uint8_t l = 2; l <= 15; l++) {
        int a = -127 + l * 66 / 15 + (int)dbm;
        int b = -127 + best * 66 / 15 + (int)dbm;
        if ((a < 0 ? -a : a) < (b < 0 ? -b : b))
            best = l;
    }
    return best;
}

/**
 * The range of the selected menu item, when it is a number that can be typed.
 * A number below the minimum is not applied yet (more digits may follow),
 * except 0 where that is allowed.
 *
 * @param zero: set if 0 is a value of its own (off).
 * @return true if it is one.
 */
static bool _ui_menuNumberRange(uint32_t *min, uint32_t *max, bool *zero)
{
    *min = 0;
    *zero = false;
    switch (state.ui_screen)
    {
        case SETTINGS_DISPLAY:
            switch (ui_state.menu_selected)
            {
#ifdef CONFIG_SCREEN_BRIGHTNESS
                case D_BRIGHTNESS:
                    *min = 5;
                    *max = 100;
                    return true;
#endif
                case D_TIMER:
                case D_DIM_TIMER:
                    *max = 3600;
                    *zero = true;
                    return true;
                case D_DIM_LEVEL:
                    *min = DIM_LEVEL_MIN;
                    *max = DIM_LEVEL_MAX;
                    return true;
                default:
                    return false;
            }
#ifdef CONFIG_M17
        case SETTINGS_M17:
            *max = 15;
            return (ui_state.menu_selected == M17_CAN);
#endif
        case SETTINGS_FM:
            switch (ui_state.menu_selected)
            {
                case FM_SQUELCH:
                    /* -61 to -127 dBm, typed without the minus */
                    *min = 61;
                    *max = 127;
                    *zero = true;
                    return true;
                case FM_POWER:
                    *min = 1;
                    *max = 5;
                    return true;
                default:
                    return false;
            }
#ifdef CONFIG_VOX
        case SETTINGS_RADIO:
            switch (_ui_radioItemAt(SETTINGS_RADIO, ui_state.menu_selected))
            {
                case R_VOX:
                    *max = VOX_LEVELS;
                    return true;
                case R_VOX_DELAY:
                    *min = 1;
                    *max = 3;
                    return true;
                default:
                    return false;
            }
#endif
#ifdef CONFIG_DMR_TX
        case SETTINGS_DMR:
            switch (ui_state.menu_selected)
            {
                case DMR_TX_CC:
                    *max = 15;
                    return true;
                case DMR_TX_TG:
                case DMR_TX_ID:
                    *min = 1;
                    *max = DMR_TX_ID_MAX;
                    return true;
                case DMR_POWER:
                    *min = 1;
                    *max = 5;
                    return true;
                default:
                    return false;
            }
#endif
#ifdef CONFIG_NXDN_RX
        case SETTINGS_NXDN:
            switch (ui_state.menu_selected)
            {
                case NXDN_RAN:
                    *max = 63;
                    return true;
#ifdef CONFIG_NXDN_TX
                case NXDN_TX_RAN:
                    *max = 63;
                    return true;
                case NXDN_TX_TG:
                case NXDN_TX_ID:
                    *min = 1;
                    *max = 65535;
                    return true;
                case NXDN_POWER:
                    *min = 1;
                    *max = 5;
                    return true;
#endif
                default:
                    return false;
            }
#endif
#ifdef CONFIG_P25
        case SETTINGS_P25:
            switch (ui_state.menu_selected)
            {
#ifdef CONFIG_P25_TX
                case P25_S_TX_TG:
                    *min = 1;
                    *max = 65535;
                    return true;
                case P25_S_TX_ID:
                    *min = 1;
                    *max = 16777215;
                    return true;
                case P25_S_POWER:
                    *min = 1;
                    *max = 5;
                    return true;
#endif
                default:
                    return false;
            }
#endif
#ifdef CONFIG_YSF
        case SETTINGS_YSF:
            switch (ui_state.menu_selected)
            {
                case S_YSF_DGID:
                    *max = 99;
                    return true;
#ifdef CONFIG_YSF_TX
                case S_YSF_TX_DGID:
                    *max = 99;
                    return true;
                case S_YSF_POWER:
                    *min = 1;
                    *max = 5;
                    return true;
#endif
                default:
                    return false;
            }
#endif
#ifdef CONFIG_DSTAR_TX
        case SETTINGS_DSTAR:
            if (ui_state.menu_selected == S_DSTAR_POWER)
            {
                *min = 1;
                *max = 5;
                return true;
            }
            return false;
#endif
        default:
            return false;
    }
}

static void _ui_menuNumberSet(uint32_t value, bool *sync_rtx)
{
    switch (state.ui_screen)
    {
        case SETTINGS_DISPLAY:
            switch (ui_state.menu_selected)
            {
#ifdef CONFIG_SCREEN_BRIGHTNESS
                case D_BRIGHTNESS:
                    state.settings.brightness = value;
                    display_setBacklightLevel(state.settings.brightness);
                    break;
#endif
                case D_TIMER:
                    state.settings.display_timer = _ui_timerFromTyped(value);
                    break;
                case D_DIM_TIMER:
                    state.settings.dimTimer = _ui_timerFromTyped(value);
                    break;
                case D_DIM_LEVEL:
                    state.settings.dimLevel = (uint8_t)value;
                    break;
                default:
                    break;
            }
            break;
#ifdef CONFIG_M17
        case SETTINGS_M17:
            state.settings.m17_can = value;
            *sync_rtx = true;
            break;
#endif
        case SETTINGS_FM:
            switch (ui_state.menu_selected)
            {
                case FM_SQUELCH:
                    state.settings.sqlLevel = _ui_squelchFromTyped(value);
                    break;
                case FM_POWER:
                    state.channel.power = _ui_powerFromTyped(value);
                    break;
                default:
                    break;
            }
            *sync_rtx = true;
            break;
#ifdef CONFIG_VOX
        case SETTINGS_RADIO:
            switch (_ui_radioItemAt(SETTINGS_RADIO, ui_state.menu_selected))
            {
                case R_VOX:
                    state.settings.voxLevel = value;
                    break;
                case R_VOX_DELAY:
                    state.settings.voxDelay = _ui_voxDelayFromTyped(value);
                    break;
                default:
                    break;
            }
            *sync_rtx = true;
            break;
#endif
#ifdef CONFIG_DMR_TX
        case SETTINGS_DMR:
            switch (ui_state.menu_selected)
            {
                case DMR_TX_CC:
                    state.settings.dmrTxCc = (uint8_t)(value + 1);
                    break;
                case DMR_TX_TG:
                    state.settings.dmrTxTg = value;
                    break;
                case DMR_TX_ID:
                    state.settings.dmrTxId = value;
                    break;
                case DMR_POWER:
                    state.channel.power = _ui_powerFromTyped(value);
                    break;
                default:
                    break;
            }
            *sync_rtx = true;
            break;
#endif
#ifdef CONFIG_NXDN_RX
        case SETTINGS_NXDN:
            switch (ui_state.menu_selected)
            {
                case NXDN_RAN:
                    state.settings.nxdnRan = (uint8_t)(value + 1);
                    _ui_nxdnApplySettings();
                    break;
#ifdef CONFIG_NXDN_TX
                case NXDN_TX_RAN:
                    state.settings.nxdnTxRan = (uint8_t)(value + 1);
                    break;
                case NXDN_TX_TG:
                    state.settings.nxdnTxTg = (uint16_t)value;
                    break;
                case NXDN_TX_ID:
                    state.settings.nxdnTxId = (uint16_t)value;
                    break;
                case NXDN_POWER:
                    state.channel.power = _ui_powerFromTyped(value);
                    break;
#endif
                default:
                    break;
            }
            *sync_rtx = true;
            break;
#endif
#ifdef CONFIG_P25
        case SETTINGS_P25:
            switch (ui_state.menu_selected)
            {
#ifdef CONFIG_P25_TX
                case P25_S_TX_TG:
                    state.settings.p25TxTg = (uint16_t)value;
                    break;
                case P25_S_TX_ID:
                    state.settings.p25TxId = value;
                    break;
                case P25_S_POWER:
                    state.channel.power = _ui_powerFromTyped(value);
                    break;
#endif
                default:
                    return;
            }
            *sync_rtx = true;
            break;
#endif
#ifdef CONFIG_YSF
        case SETTINGS_YSF:
            switch (ui_state.menu_selected)
            {
                case S_YSF_DGID:
                    state.settings.ysfDgId = (uint8_t)value;
                    if (state.channel.mode == OPMODE_YSF)
                        state.channel.ysf.rxDgId = 0;
                    _ui_ysfApplySettings();
                    break;
#ifdef CONFIG_YSF_TX
                case S_YSF_TX_DGID:
                    state.settings.ysfTxDgId = (uint8_t)value;
                    break;
                case S_YSF_POWER:
                    state.channel.power = _ui_powerFromTyped(value);
                    break;
#endif
                default:
                    return;
            }
            *sync_rtx = true;
            break;
#endif
#ifdef CONFIG_DSTAR_TX
        case SETTINGS_DSTAR:
            if (ui_state.menu_selected == S_DSTAR_POWER)
            {
                state.channel.power = _ui_powerFromTyped(value);
                *sync_rtx = true;
            }
            break;
#endif
        default:
            break;
    }
}

/**
 * A number key on a menu item that holds a number sets it: 7 then 0 is 70.
 * Each digit is applied at once, once the number is in range; a pause,
 * another item, or a number too big starts again from the digit.
 *
 * @return true if the key was taken.
 */
static bool _ui_menuNumberKey(kbd_msg_t msg, bool *sync_rtx)
{
    if (msg.long_press || msg.repeat || !input_isNumberPressed(msg))
        return false;

    uint32_t min, max;
    bool zero;
    if (!_ui_menuNumberRange(&min, &max, &zero))
        return false;

    long long now = getTick();
    uint32_t digit = input_getPressedNumber(msg);
    uint64_t next = (uint64_t)num_entry_value * 10 + digit;
    uint32_t typed = (next > max) ? max + 1 : (uint32_t)next;
    if ((now - num_entry_tick >= NUM_ENTRY_TIMEOUT_MS)
        || (num_entry_screen != state.ui_screen)
        || (num_entry_item != ui_state.menu_selected) || (typed > max))
        typed = digit;

    num_entry_value = typed;
    num_entry_tick = now;
    num_entry_screen = state.ui_screen;
    num_entry_item = ui_state.menu_selected;

    /* Below the minimum: wait for the next digit (7 on the way to 70),
     * unless 0 is a value of its own */
    if ((typed >= min) || (zero && typed == 0))
        _ui_menuNumberSet(typed, sync_rtx);
    return true;
}

void ui_updateFSM(bool *sync_rtx)
{
    // Check for events
    if(evQueue_wrPos == evQueue_rdPos) return;

    // Pop an event from the queue
    uint8_t newTail = (evQueue_rdPos + 1) % MAX_NUM_EVENTS;
    event_t event   = evQueue[evQueue_rdPos];
    evQueue_rdPos   = newTail;

#ifdef CONFIG_CHEDITS
    // A change to the memory channel by the last event: kept
    _ui_noteChannelEdit();
#endif

    // There is some event to process, we need an UI redraw.
    // UI redraw request is cancelled if we're in standby mode.
    redraw_needed = true;
    if(standby) redraw_needed = false;

    // Check if battery has enough charge to operate.
    // Check is skipped if there is an ongoing transmission, since the voltage
    // drop caused by the RF PA power absorption causes spurious triggers of
    // the low battery alert.
    bool txOngoing = platform_getPttStatus();
    if((txOngoing || (rtx_getCurrentStatus().opStatus == TX))
       && ui_state.dw_active)
        _ui_dwRestore(sync_rtx);
#if !defined(PLATFORM_TTWRPLUS)
    // APRS transmits without PTT
    if ((!state.emergency) && (!txOngoing)
        && (rtx_getCurrentStatus().opStatus != TX) && (state.charge <= 0))
    {
        state.ui_screen = LOW_BAT;
        if(event.type == EVENT_KBD && event.payload)
        {
            state.ui_screen = MAIN_VFO;
            state.emergency = true;
            state.txDisable = false;
            *sync_rtx = true;
        }
#ifdef CONFIG_SPECTRUM
        if(spectrum_requested())
            _ui_spectrumLeave(sync_rtx);
#endif
#ifdef CONFIG_APRS
        if(aprs_requested())
        {
            aprs_stop();
            *sync_rtx = true;
        }
#endif
#ifdef CONFIG_SCAN
        if(rscanActive)
            _ui_rscanLeaveRestore(sync_rtx);
#endif
        _ui_dwRestore(sync_rtx);
        return;
    }
#endif // PLATFORM_TTWRPLUS

    // Transmitting (PTT or VOX) stops a replay or a saved call playing: it
    // would go on over the transmission
    static bool wasTx = false;
    bool nowTx = txOngoing || (rtx_getCurrentStatus().opStatus == TX);
    if(nowTx && !wasTx)
    {
        #ifdef CONFIG_REPLAY
        replay_stop();
        #endif
        #ifdef CONFIG_TETRA_CALLREC
        uint32_t seq;
        uint16_t played, length;
        if(tetraCallRec_playing(&seq, &played, &length))
            tetraCallRec_stop();
        #endif
    }
    wasTx = nowTx;

    // Unlatch and exit from macro menu on PTT press
    if(macro_latched && txOngoing)
    {
        macro_latched = false;
        macro_menu = false;
    }

    // PTT on any other screen (menus, lists, settings): back to the main
    // screen, transmit allowed. Not in the self test, which shows PTT
    bool onMain = (state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM);
    #ifdef CONFIG_BCAST_FM
    onMain = onMain || (state.ui_screen == BCAST_FM);
    #endif
    #ifdef CONFIG_SELFTEST
    onMain = onMain || (state.ui_screen == SELF_TEST);
    #endif
    if(txOngoing && !onMain && (state.ui_screen != LOW_BAT))
    {
        state.ui_screen = (ui_state.last_main_state == MAIN_MEM) ? MAIN_MEM
                                                                 : MAIN_VFO;
        ui_state.edit_mode = false;
        macro_menu = false;
        state.txDisable = false;
        *sync_rtx = true;
    }

    _ui_takeModeRequest(txOngoing, sync_rtx);
    _ui_takeSettingsChange(sync_rtx);

#ifdef CONFIG_SPECTRUM
    // Band scope has the radio only on its screen: whatever left it (PTT,
    // low battery, a mode request) stops the sweep and restores the channel
    if(spectrum_requested() && (state.ui_screen != SPECTRUM))
        _ui_spectrumLeave(sync_rtx);
#endif

#ifdef CONFIG_APRS
    // APRS has the radio only on its screens: whatever left them (PTT, low
    // battery, a side key function) gives the radio back to the channel
    if(aprs_requested() && (state.ui_screen != APRS_LIST)
       && (state.ui_screen != APRS_DETAIL))
    {
        aprs_stop();
        *sync_rtx = true;
    }
#endif
#ifdef CONFIG_SCAN
    // Range scan has the radio only on its screen: restore if left abruptly
    if(rscanActive && (state.ui_screen != RANGE_SCAN))
        _ui_rscanLeaveRestore(sync_rtx);
#endif

    long long now = getTick();
    // Process pressed keys
    if(event.type == EVENT_KBD)
    {
        kbd_msg_t msg;
        msg.value = event.payload;
        if(ui_state.dw_active && (msg.keys != 0))
            _ui_dwRestore(sync_rtx);
        bool f1Handled = false;
        enum vpQueueFlags queueFlags = vp_getVoiceLevelQueueFlags();
#ifdef CONFIG_KEY_REPEAT
        // Up or down kept pressed repeats in menus and lists only
        if(msg.repeat && !_ui_repeatScreen())
            return;
#endif
#ifdef CONFIG_TORCH
        // P1: torch, on any screen, without waking the display (not in the
        // self test, which shows the key)
        if((state.ui_screen != SELF_TEST) && _ui_torchKey(msg))
            return;
#endif
        // If we get out of standby, we ignore the kdb event
        // unless is the MONI key for the MACRO functions
        if (_ui_exitStandby(now) && !(msg.keys & KEY_MONI))
            return;
#ifdef CONFIG_SELFTEST
        // The self test takes every key, the side key too
        if(state.ui_screen == SELF_TEST)
        {
            _ui_selfTestKey(msg);
            return;
        }
#endif
        // If MONI is pressed, activate MACRO functions
        bool moniPressed = msg.keys & KEY_MONI;
        if(moniPressed || macro_latched)
        {
            macro_menu = true;

            if(state.settings.macroMenuLatch == 1)
            {
                // long press moni on its own latches function.
                if (moniPressed && msg.long_press && !macro_latched)
                {
                    macro_latched = true;
                    vp_beep(BEEP_FUNCTION_LATCH_ON, LONG_BEEP);
                }
                else if (moniPressed && macro_latched)
                {
                    macro_latched = false;
                    vp_beep(BEEP_FUNCTION_LATCH_OFF, LONG_BEEP);
                }
            }

            _ui_fsm_menuMacro(msg, sync_rtx);
            return;
        }
        else
        {
            macro_menu = false;
        }
#if defined(PLATFORM_TTWRPLUS)
        // T-TWR Plus has no KEY_MONI, using KEY_VOLDOWN long press instead
        if ((msg.keys & KEY_VOLDOWN) && msg.long_press)
        {
            macro_menu = true;
            macro_latched = true;
        }
#endif // PLA%FORM_TTWRPLUS

        if(state.tone_enabled && !(msg.keys & KEY_HASH))
        {
            state.tone_enabled = false;
            *sync_rtx = true;
        }

#ifdef CONFIG_DTMF
        // Keypad keys while transmitting: DTMF
        if(_ui_dtmfKey(msg))
            return;
#endif
#ifdef CONFIG_REPLAY
        // P2: instant replay
        if(_ui_replayKey(msg))
            return;
#endif

        int priorUIScreen = state.ui_screen;
        if(state.ui_screen <= SELF_TEST)
            menuSelOfScreen[state.ui_screen] = ui_state.menu_selected;
        // A number typed on a menu item holding one sets it
        if(!_ui_menuNumberKey(msg, sync_rtx))
        switch(state.ui_screen)
        {
            // VFO screen
            case MAIN_VFO:
            {
                // Enable Tx in MAIN_VFO mode
                if (state.txDisable)
                {
                    state.txDisable = false;
                    *sync_rtx = true;
                }

                // Break out of the FSM if the keypad is locked but allow the
                // use of the hash key in FM mode for the 1750Hz tone.
                bool skipLock =  (state.channel.mode == OPMODE_FM)
                              && (msg.keys == KEY_HASH);

                if ((ui_state.input_locked == true) && (skipLock == false))
                    break;

                if(ui_state.edit_mode)
                {
                    #ifdef CONFIG_M17
                    if(state.channel.mode == OPMODE_M17)
                    {
                        if(msg.keys & KEY_ENTER)
                        {
                            _ui_textInputConfirm(ui_state.new_callsign);
                            // Save selected dst ID and disable input mode
                            strncpy(state.settings.m17_dest, ui_state.new_callsign, 10);
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                            vp_announceM17Info(NULL,  ui_state.edit_mode,
                                               queueFlags);
                        }
                        else if(msg.keys & KEY_HASH)
                        {
                            // Save selected dst ID and disable input mode
                            strncpy(state.settings.m17_dest, "", 1);
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                            vp_announceM17Info(NULL,  ui_state.edit_mode,
                                               queueFlags);
                        }
                        else if(msg.keys & KEY_ESC)
                            // Discard selected dst ID and disable input mode
                            ui_state.edit_mode = false;
                        else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            _ui_textInputDel(ui_state.new_callsign);
                        else if(input_isCharPressed(msg))
                            _ui_textInputKeypad(ui_state.new_callsign, 9, msg, true);
                        break;
                    }
                    #endif
                }
                else
                {
                    #ifdef CONFIG_SCAN
                    if(_ui_scanKey(msg, sync_rtx))
                    {
                        // Scanning: up, down, or stop
                    }
                    else
                    #endif
                    #ifdef CONFIG_TETRA
                    if(_ui_tetraKeys(msg))
                    {
                        // TETRA filter, hold, line 1 or recent calls
                    }
                    else
                    #endif
                    #ifdef CONFIG_DMR_RX
                    if(_ui_dmrKeys(msg))
                    {
                        // DMR filters or recent calls
                    }
                    else
                    #endif
                    #ifdef CONFIG_P25
                    if(_ui_p25Keys(msg))
                    {
                        // P25 skip, TG hold, NAC lock, or recent calls
                    }
                    else
                    #endif
                    #ifdef CONFIG_YSF
                    if(_ui_ysfKeys(msg))
                    {
                        // YSF skip, DG-ID lock, or recent calls
                    }
                    else
                    #endif
                    #ifdef CONFIG_DSTAR
                    if(_ui_dstarKeys(msg))
                    {
                        // D-STAR skip or recent calls
                    }
                    else
                    #endif
                    #ifdef CONFIG_UI_FM_SCREEN
                    if(_ui_vfoNumberKeys(msg, sync_rtx))
                    {
                        // A frequency typed on release, or a long shortcut
                    }
                    else
                    #endif
                    #ifdef CONFIG_FAST_COPY
                    if(_ui_fastCopyKey(msg))
                    {
                        // Long *: read a nearby radio
                    }
                    else
                    #endif
                    if(msg.keys & KEY_ENTER)
                    {
                        // Save current main state
                        ui_state.last_main_state = state.ui_screen;
                        // Open Menu
                        state.ui_screen = MENU_TOP;
                        // The selected item will be announced when the item is first selected.
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        // Save VFO channel
                        state.vfo_channel = state.channel;
                        #ifdef UI_MEMORY_BY_MODE
                        if(state.channel.mode <= OPMODE_DSTAR)
                        {
                            vfoOfMode[state.channel.mode] = state.channel;
                            vfoOfModeSet[state.channel.mode] = true;
                        }
                        int result = _ui_fsm_enterMemory(sync_rtx);
                        #else
                        int result = _ui_fsm_loadChannel(state.channel_index, sync_rtx);
                        #endif
                        // Read successful and channel is valid
                        if(result != -1)
                        {
                            // Switch to MEM screen
                            state.ui_screen = MAIN_MEM;
                            // anounce the active channel name.
                            vp_announceChannelName(&state.channel,
                                                   state.channel_number,
                                                   queueFlags);
                        }
                    }
                    else if(msg.keys & KEY_HASH)
                    {
                        #ifdef CONFIG_M17
                        // Only enter edit mode when using M17
                        if(state.channel.mode == OPMODE_M17)
                        {
                            // Enable dst ID input
                            ui_state.edit_mode = true;
                            // Reset text input variables
                            _ui_textInputReset(ui_state.new_callsign,
                                    sizeof(ui_state.new_callsign));
                            vp_announceM17Info(NULL,  ui_state.edit_mode,
                                               queueFlags);
                        }
                        else
                        #endif
                        {
                            if(!state.tone_enabled)
                            {
                                state.tone_enabled = true;
                                *sync_rtx = true;
                            }
                        }
                    }
                    else if(msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                    {
                        // Increment TX and RX frequency of 12.5KHz
                        if(_ui_freq_check_limits(state.channel.rx_frequency + freq_steps[state.step_index]) &&
                           _ui_freq_check_limits(state.channel.tx_frequency + freq_steps[state.step_index]))
                        {
                            state.channel.rx_frequency += freq_steps[state.step_index];
                            state.channel.tx_frequency += freq_steps[state.step_index];
#ifdef CONFIG_P25
                            _ui_p25VfoFreqChanged(&state.channel);
#endif
                            *sync_rtx = true;
                            vp_announceFrequencies(state.channel.rx_frequency,
                                                   state.channel.tx_frequency,
                                                   queueFlags);
                        }
                    }
                    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                    {
                        // Decrement TX and RX frequency of 12.5KHz
                        if(_ui_freq_check_limits(state.channel.rx_frequency - freq_steps[state.step_index]) &&
                           _ui_freq_check_limits(state.channel.tx_frequency - freq_steps[state.step_index]))
                        {
                            state.channel.rx_frequency -= freq_steps[state.step_index];
                            state.channel.tx_frequency -= freq_steps[state.step_index];
#ifdef CONFIG_P25
                            _ui_p25VfoFreqChanged(&state.channel);
#endif
                            *sync_rtx = true;
                            vp_announceFrequencies(state.channel.rx_frequency,
                                                   state.channel.tx_frequency,
                                                   queueFlags);
                        }
                    }
                    else if(msg.keys & KEY_F1)
                    {
                        if (state.settings.vpLevel > vpBeep)
                        {// quick press repeat vp, long press summary.
                            if (msg.long_press)
                                vp_announceChannelSummary(&state.channel, 0,
                                                          state.bank, vpAllInfo);
                            else
                                vp_replayLastPrompt();
                            f1Handled = true;
                        }
                    }
                    else if(input_isNumberPressed(msg))
                    {
                        // Open Frequency input screen
                        state.ui_screen = MAIN_VFO_INPUT;
                        // Reset input position and selection
                        ui_state.input_position = 1;
                        ui_state.input_set = SET_RX;
                        // do not play  because we will also announce the number just entered.
                        vp_announceInputReceiveOrTransmit(false, vpqInit);
                        vp_queueInteger(input_getPressedNumber(msg));
                        vp_play();

                        ui_state.new_rx_frequency = 0;
                        ui_state.new_tx_frequency = 0;
                        // Save pressed number to calculare frequency and show in GUI
                        ui_state.input_number = input_getPressedNumber(msg);
                        // Calculate portion of the new frequency
                        ui_state.new_rx_frequency = _ui_freq_add_digit(ui_state.new_rx_frequency,
                                                                       ui_state.input_position,
                                                                       ui_state.input_number);
                    }
                }
            }
                break;
            // VFO frequency input screen
            case MAIN_VFO_INPUT:
                // Only the 5 typed, and held: change mode, not frequency
                if(_ui_isModeKey(msg) && (ui_state.input_set == SET_RX)
                   && (ui_state.input_position == 1)
                   && (ui_state.input_number == 5))
                {
                    state.ui_screen = MAIN_VFO;
                    _ui_cycleMode(sync_rtx, queueFlags);
                }
                #ifdef CONFIG_SCAN
                // Only the 0 typed, and held: scan in FM (no frequency
                // starts with 0)
                else if(msg.long_press && (msg.keys == KEY_0)
                        && (ui_state.input_set == SET_RX)
                        && (ui_state.input_position == 1)
                        && (ui_state.input_number == 0)
                        && (state.channel.mode == OPMODE_FM))
                {
                    state.ui_screen = MAIN_VFO;
                    _ui_scanStart(sync_rtx);
                }
                #endif
                else if(msg.keys & KEY_ENTER)
                {
                    #ifdef CONFIG_UI_FM_SCREEN
                    _ui_fsm_applyVfoFreq(sync_rtx);
                    #else
                    _ui_fsm_confirmVFOInput(sync_rtx);
                    #endif
                }
                else if(msg.keys & KEY_ESC)
                {
                    // Cancel frequency input, return to VFO mode
                    state.ui_screen = MAIN_VFO;
                }
                #ifdef CONFIG_UI_FM_SCREEN
                else if(msg.keys & (KEY_UP | KEY_DOWN))
                {
                    // No transmit frequency to switch to
                }
                #endif
                else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN)
                {
                    if(ui_state.input_set == SET_RX)
                    {
                        ui_state.input_set = SET_TX;
                        vp_announceInputReceiveOrTransmit(true, queueFlags);
                    }
                    else if(ui_state.input_set == SET_TX)
                    {
                        ui_state.input_set = SET_RX;
                        vp_announceInputReceiveOrTransmit(false, queueFlags);
                    }
                    // Reset input position
                    ui_state.input_position = 0;
                }
                else if(input_isNumberPressed(msg))
                {
                    _ui_fsm_insertVFONumber(msg, sync_rtx);
                }
                break;
            // MEM screen
            case MAIN_MEM:
                // Enable Tx in MAIN_MEM mode
                if (state.txDisable)
                {
                    state.txDisable = false;
                    *sync_rtx = true;
                }
                // Long 9 unlocks the keypad, as side key + 9 does
                if (ui_state.input_locked && msg.long_press
                    && (msg.keys == KEY_9))
                {
                    ui_state.input_locked = false;
                    break;
                }
                if (ui_state.input_locked)
                    break;
                // M17 Destination callsign input
                if(ui_state.edit_mode)
                {
                    {
                        if(msg.keys & KEY_ENTER)
                        {
                            _ui_textInputConfirm(ui_state.new_callsign);
                            // Save selected dst ID and disable input mode
                            strncpy(state.settings.m17_dest, ui_state.new_callsign, 10);
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                        }
                        else if(msg.keys & KEY_HASH)
                        {
                            // Save selected dst ID and disable input mode
                            strncpy(state.settings.m17_dest, "", 1);
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                        }
                        else if(msg.keys & KEY_ESC)
                            // Discard selected dst ID and disable input mode
                            ui_state.edit_mode = false;
                        else if(msg.keys & KEY_F1)
                        {
                            if (state.settings.vpLevel > vpBeep)
                            {
                                // Quick press repeat vp, long press summary.
                                if (msg.long_press)
                                {
                                    vp_announceChannelSummary(
                                            &state.channel,
                                            state.channel_index,
                                            state.bank,
                                            vpAllInfo);
                                }
                                else
                                {
                                    vp_replayLastPrompt();
                                }

                                f1Handled = true;
                            }
                        }
                        else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            _ui_textInputDel(ui_state.new_callsign);
                        else if(input_isCharPressed(msg))
                            _ui_textInputKeypad(ui_state.new_callsign, 9, msg, true);
                        break;
                    }
                }
                else
                {
                    #ifdef CONFIG_SCAN
                    if(_ui_scanKey(msg, sync_rtx))
                    {
                        // Scanning: up, down, or stop
                    }
                    else
                    #endif
                    if(_ui_memNumberKeys(msg, sync_rtx))
                    {
                        // Channel number, or a long press function
                    }
                    else
                    #ifdef CONFIG_TETRA
                    if(_ui_tetraKeys(msg))
                    {
                        // TETRA filter, hold, line 1 or recent calls
                    }
                    else
                    #endif
                    #ifdef CONFIG_DMR_RX
                    if(_ui_dmrKeys(msg))
                    {
                        // DMR filters or recent calls
                    }
                    else
                    #endif
                    #ifdef CONFIG_P25
                    if(_ui_p25Keys(msg))
                    {
                        // P25 skip, TG hold, NAC lock, or recent calls
                    }
                    else
                    #endif
                    #ifdef CONFIG_YSF
                    if(_ui_ysfKeys(msg))
                    {
                        // YSF skip, DG-ID lock, or recent calls
                    }
                    else
                    #endif
                    #ifdef CONFIG_DSTAR
                    if(_ui_dstarKeys(msg))
                    {
                        // D-STAR skip or recent calls
                    }
                    else
                    #endif
                    #ifdef CONFIG_FAST_COPY
                    if(_ui_fastCopyKey(msg))
                    {
                        // Long *: read a nearby radio
                    }
                    else
                    #endif
                    if(msg.keys & KEY_ENTER)
                    {
                        // Save current main state
                        ui_state.last_main_state = state.ui_screen;
                        // Open Menu
                        state.ui_screen = MENU_TOP;
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        #ifdef UI_MEMORY_BY_MODE
                        // Remembered for coming back in this mode
                        if(state.channel.mode <= OPMODE_DSTAR)
                            memoryIndexOfMode[state.channel.mode] =
                                state.channel_index;
                        _ui_fsm_vfoOfMode();
                        #endif
                        // Restore VFO channel
                        state.channel = state.vfo_channel;
#ifdef CONFIG_P25
                        if(state.channel.mode == OPMODE_P25)
                            _ui_p25ApplySettings();
#endif
#ifdef CONFIG_YSF
                        if(state.channel.mode == OPMODE_YSF)
                            _ui_ysfApplySettings();
#endif
                        // Update RTX configuration
                        *sync_rtx = true;
                        // Switch to VFO screen
                        state.ui_screen = MAIN_VFO;
                    }
                    else if(msg.keys & KEY_HASH)
                    {
                        // Only enter edit mode when using M17
                        if(state.channel.mode == OPMODE_M17)
                        {
                            // Enable dst ID input
                            ui_state.edit_mode = true;
                            // Reset text input variables
                            _ui_textInputReset(ui_state.new_callsign,
                                    sizeof(ui_state.new_callsign));
                        }
                        else
                        {
                            if(!state.tone_enabled)
                            {
                                state.tone_enabled = true;
                                *sync_rtx = true;
                            }
                        }
                    }
                    else if(msg.keys & KEY_F1)
                    {
                        if (state.settings.vpLevel > vpBeep)
                        {// quick press repeat vp, long press summary.
                            if (msg.long_press)
                            {
                                vp_announceChannelSummary(&state.channel,
                                                          state.channel_number,
                                                          state.bank, vpAllInfo);
                            }
                            else
                            {
                                vp_replayLastPrompt();
                            }

                            f1Handled = true;
                        }
                    }
                    else if(msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                    {
                        #ifdef UI_MEMORY_BY_MODE
                        _ui_fsm_stepMemory(1, sync_rtx);
                        #else
                        _ui_fsm_loadChannel(state.channel_index + 1, sync_rtx);
                        #endif
                        vp_announceChannelName(&state.channel,
                                               state.channel_number,
                                               queueFlags);
                    }
                    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                    {
                        #ifdef UI_MEMORY_BY_MODE
                        _ui_fsm_stepMemory(-1, sync_rtx);
                        #else
                        _ui_fsm_loadChannel(state.channel_index - 1, sync_rtx);
                        #endif
                        vp_announceChannelName(&state.channel,
                                               state.channel_number,
                                               queueFlags);
                    }
                }
                break;
            // Top menu screen
            #ifdef UI_CALL_HISTORY
            // Menu > Saved calls: each mode's calls
            case CALLS_MENU:
            {
                char entry[32];
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    if(ui_state.menu_selected > 0)
                        ui_state.menu_selected--;
                }
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                {
                    if(_ui_getCallsMenuEntry(entry, sizeof(entry),
                                             ui_state.menu_selected + 1) == 0)
                        ui_state.menu_selected++;
                }
                else if(msg.keys & KEY_ENTER)
                {
                    if(ui_state.menu_selected < HISTORY_MODES)
                        _ui_historyShow(callsMenuModes[ui_state.menu_selected],
                                        CALLS_MENU);
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            }
            #endif
            #ifdef CONFIG_DMR_RX
            // DMR recent calls: Up and Down scroll
            case DMR_RECENT:
                if(msg.long_press)
                    break;
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    if(ui_state.menu_selected > 0)
                        ui_state.menu_selected--;
                }
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                {
                    struct dmrStatus ds;
                    dmr_getStatus(&ds);
                    if(ui_state.menu_selected + 1 < ds.nRecent)
                        ui_state.menu_selected++;
                }
                else if(msg.keys & (KEY_ESC | KEY_0 | KEY_ENTER))
                {
                    state.ui_screen = ui_state.last_main_state;
                }
                break;
            #endif
            #ifdef CONFIG_P25
            // P25 recent calls: Up and Down scroll
            case P25_RECENT:
                if(msg.long_press)
                    break;
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    if(ui_state.menu_selected > 0)
                        ui_state.menu_selected--;
                }
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                {
                    if(ui_state.menu_selected + 1 < p25Status_recentCount())
                        ui_state.menu_selected++;
                }
                else if(msg.keys & (KEY_ESC | KEY_0 | KEY_ENTER))
                {
                    state.ui_screen = ui_state.last_main_state;
                }
                break;
            #endif
            #ifdef CONFIG_YSF
            // YSF recent calls: Up and Down scroll
            case YSF_RECENT:
                if(msg.long_press)
                    break;
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    if(ui_state.menu_selected > 0)
                        ui_state.menu_selected--;
                }
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                {
                    if(ui_state.menu_selected + 1 < ysf_statusRecentCount())
                        ui_state.menu_selected++;
                }
                else if(msg.keys & (KEY_ESC | KEY_0 | KEY_ENTER))
                {
                    state.ui_screen = ui_state.last_main_state;
                }
                break;
            #endif
            #ifdef CONFIG_DSTAR
            // D-STAR recent calls: Up and Down scroll
            case DSTAR_RECENT:
                if(msg.long_press)
                    break;
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    if(ui_state.menu_selected > 0)
                        ui_state.menu_selected--;
                }
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                {
                    if(ui_state.menu_selected + 1 < dstarStatus_recentCount())
                        ui_state.menu_selected++;
                }
                else if(msg.keys & (KEY_ESC | KEY_0 | KEY_ENTER))
                {
                    state.ui_screen = ui_state.last_main_state;
                }
                break;
            #endif
            #ifdef CONFIG_SPECTRUM
            case SPECTRUM:
                _ui_spectrumKey(msg, sync_rtx);
                break;
            // Band scope: Center typed, Bandwidth and Step cycled, Start
            case SPECTRUM_MENU:
                if(msg.long_press)
                    break;
                if(ui_state.edit_mode && (ui_state.menu_selected == 0))
                    _ui_freqTypeKey(msg, &ui_state.spec_center);
                else if(ui_state.edit_mode)
                {
                    int d = (msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT)) ? 1
                          : (msg.keys & (KEY_DOWN | KEY_LEFT | KNOB_LEFT)) ? -1
                          : 0;
                    int n = (int)n_freq_steps;
                    if(ui_state.menu_selected == 1)
                        ui_state.spec_zoom = (ui_state.spec_zoom
                                              + SPECTRUM_ZOOMS + d)
                                             % SPECTRUM_ZOOMS;
                    else
                        ui_state.spec_step_index = (ui_state.spec_step_index
                                                    + n + d) % n;
                    if(msg.keys & (KEY_ENTER | KEY_ESC))
                        ui_state.edit_mode = false;
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(4);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(4);
                else if((msg.keys & KEY_ENTER) && (ui_state.menu_selected == 3))
                {
                    ui_state.spec_from_menu = true;
                    _ui_spectrumStart(sync_rtx);
                }
                else if(msg.keys & KEY_ENTER)
                {
                    ui_state.edit_mode = true;
                    ui_state.input_position = 0;
                    ui_state.new_rx_frequency = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            #endif
            #ifdef CONFIG_APRS
            // APRS: Preset, Custom, SSID, Message, Auto Bcn, Start
            case APRS_MENU:
                if(msg.long_press)
                    break;
                if(ui_state.edit_mode && (ui_state.menu_selected == 1))
                {
                    // Through a copy: settings_t is packed
                    uint32_t hz = state.settings.aprsFreq;
                    _ui_freqTypeKey(msg, &hz);
                    state.settings.aprsFreq = hz;
                    aprs_setFrequency(hz);
                }
                else if(ui_state.edit_mode)
                {
                    int d = (msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT)) ? 1
                          : (msg.keys & (KEY_DOWN | KEY_LEFT | KNOB_LEFT)) ? -1
                          : 0;
                    if(d != 0)
                    {
                        switch(ui_state.menu_selected)
                        {
                            case 0:
                            {
                                int n = aprs_nPresets;
                                int i = _ui_aprsPreset();
                                i = (i < 0) ? 0 : (i + n + d) % n;
                                state.settings.aprsFreq = aprs_presets[i].freq;
                                aprs_setFrequency(aprs_presets[i].freq);
                                break;
                            }
                            case 2:
                                state.settings.aprsSsid = (uint8_t)(
                                    (state.settings.aprsSsid + 16 + d) % 16);
                                break;
                            case 3:
                                state.settings.aprsBeaconMsg = (uint8_t)(
                                    (state.settings.aprsBeaconMsg
                                     + APRS_BEACON_MSG_COUNT + d)
                                    % APRS_BEACON_MSG_COUNT);
                                break;
                            case 4:
                                state.settings.aprsBeaconInt = (uint8_t)(
                                    (state.settings.aprsBeaconInt
                                     + APRS_BEACON_INTERVAL_COUNT + d)
                                    % APRS_BEACON_INTERVAL_COUNT);
                                break;
                        }
                    }
                    if(msg.keys & (KEY_ENTER | KEY_ESC))
                        ui_state.edit_mode = false;
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(6);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(6);
                else if((msg.keys & KEY_ENTER) && (ui_state.menu_selected == 5))
                {
                    aprs_start();
                    ui_state.aprs_toast = NULL;
                    ui_state.aprs_bcn_tick = now;
                    *sync_rtx = true;
                    ui_state.menu_selected = 0;
                    state.ui_screen = APRS_LIST;
                }
                else if(msg.keys & KEY_ENTER)
                {
                    ui_state.edit_mode = true;
                    ui_state.input_position = 0;
                    ui_state.new_rx_frequency = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            // Stations heard, most recent first: green shows one, # beacons, red stops
            case APRS_LIST:
                if(msg.long_press)
                    break;
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    if(ui_state.menu_selected > 0)
                        ui_state.menu_selected--;
                }
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                {
                    if(ui_state.menu_selected + 1 < aprs_heardCount())
                        ui_state.menu_selected++;
                }
                else if(msg.keys & KEY_HASH)
                {
                    _ui_aprsSendBeacon(now);
                }
                else if(msg.keys & KEY_ENTER)
                {
                    aprs_station_t st;
                    if(aprs_heardGet(ui_state.menu_selected, &st))
                    {
                        memcpy(ui_state.aprs_call, st.call,
                               sizeof(ui_state.aprs_call));
                        ui_state.aprs_scroll = 0;
                        state.ui_screen = APRS_DETAIL;
                    }
                }
                else if(msg.keys & KEY_ESC)
                {
                    aprs_stop();
                    ui_state.aprs_toast = NULL;
                    *sync_rtx = true;
                    ui_state.menu_selected = 5;
                    state.ui_screen = APRS_MENU;
                }
                break;
            // One station: up and down scroll, red back to the list
            case APRS_DETAIL:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    if(ui_state.aprs_scroll > 0)
                        ui_state.aprs_scroll--;
                }
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    ui_state.aprs_scroll++;
                else if(msg.keys & (KEY_ESC | KEY_ENTER))
                    state.ui_screen = APRS_LIST;
                break;
            #endif
            // Dual-Watch / Priority Channel menu
            case DW_MENU:
                if(msg.long_press)
                    break;
                if(ui_state.edit_mode && (ui_state.menu_selected == 1))
                {
                    uint32_t hz = state.settings.dwFreq;
                    _ui_freqTypeKey(msg, &hz);
                    state.settings.dwFreq = hz;
                }
                else if(ui_state.edit_mode)
                {
                    if(msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT
                                   | KNOB_LEFT | KNOB_RIGHT))
                    {
                        state.settings.dwEnabled = state.settings.dwEnabled ? 0 : 1;
                        if(state.settings.dwEnabled && (state.settings.dwFreq == 0))
                            state.settings.dwFreq = 146520000U;
                        if(!state.settings.dwEnabled)
                            _ui_dwRestore(sync_rtx);
                    }
                    else if(msg.keys & (KEY_ENTER | KEY_ESC))
                        ui_state.edit_mode = false;
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(3);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(3);
                else if((msg.keys & KEY_ENTER) && (ui_state.menu_selected == 2))
                {
                    if(state.settings.dwEnabled && (state.settings.dwFreq == 0))
                        state.settings.dwFreq = 146520000U;
                    ui_state.dw_tick = 0;
                    state.ui_screen = ui_state.last_main_state;
                    state.txDisable = false;
                    *sync_rtx = true;
                }
                else if(msg.keys & KEY_ENTER)
                {
                    ui_state.edit_mode = true;
                    ui_state.input_position = 0;
                    ui_state.new_rx_frequency = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            #ifdef CONFIG_SCAN
            // Custom Range Scanner setup: Lower, Upper, Step, Start
            case RANGE_SCAN_MENU:
                if(msg.long_press)
                    break;
                if(ui_state.edit_mode && (ui_state.menu_selected == 0))
                {
                    uint32_t hz = state.settings.scanRangeLo;
                    _ui_freqTypeKey(msg, &hz);
                    state.settings.scanRangeLo = hz;
                }
                else if(ui_state.edit_mode && (ui_state.menu_selected == 1))
                {
                    uint32_t hz = state.settings.scanRangeHi;
                    _ui_freqTypeKey(msg, &hz);
                    state.settings.scanRangeHi = hz;
                }
                else if(ui_state.edit_mode)
                {
                    int d = (msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT)) ? 1
                          : (msg.keys & (KEY_DOWN | KEY_LEFT | KNOB_LEFT)) ? -1
                          : 0;
                    int n = (int)n_freq_steps;
                    if(d != 0)
                        state.settings.scanRangeStep = (uint8_t)(
                            (state.settings.scanRangeStep + n + d) % n);
                    if(msg.keys & (KEY_ENTER | KEY_ESC))
                        ui_state.edit_mode = false;
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(4);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(4);
                else if((msg.keys & KEY_ENTER) && (ui_state.menu_selected == 3))
                {
                    _ui_rscanStart(sync_rtx);
                }
                else if(msg.keys & KEY_ENTER)
                {
                    ui_state.edit_mode = true;
                    ui_state.input_position = 0;
                    ui_state.new_rx_frequency = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            // Custom Range Scanner active screen
            case RANGE_SCAN:
                if(msg.long_press)
                    break;
                if(msg.keys & (KEY_UP | KNOB_RIGHT))
                {
                    _ui_rscanStep(1, now, sync_rtx);
                }
                else if(msg.keys & (KEY_DOWN | KNOB_LEFT))
                {
                    _ui_rscanStep(-1, now, sync_rtx);
                }
                else if(msg.keys & KEY_ENTER)
                {
                    freq_t hz = state.channel.rx_frequency;
                    if(!_ui_freq_check_limits(hz))
                        break;
                    uint16_t tone = ui_state.rscan_tone;
                    state.channel = (ui_state.rscan_saved_scr == MAIN_MEM)
                                        ? state.vfo_channel
                                        : ui_state.rscan_saved;
                    if(state.channel.mode != OPMODE_FM)
                    {
#ifdef UI_MEMORY_BY_MODE
                        if(state.channel.mode < ARRAY_SIZE(vfoOfMode))
                        {
                            vfoOfMode[state.channel.mode] = state.channel;
                            vfoOfModeSet[state.channel.mode] = true;
                        }
#endif
                        memset(&state.channel.m17, 0,
                               sizeof(state.channel.m17));
                        state.channel.rxDcs = 0;
                        state.channel.txDcs = 0;
                        state.channel.rxDcsInv = 0;
                        state.channel.txDcsInv = 0;
                    }
                    state.channel.mode = OPMODE_FM;
                    state.channel.rx_frequency = hz;
                    state.channel.tx_frequency = hz;
                    state.channel.rx_only = 0;
                    state.channel.name[0] = '\0';
                    _ui_rscanApplyToneToChannel(&state.channel, tone);
                    state.vfo_channel = state.channel;
                    rscanActive = false;
                    ui_state.rscan_busy = false;
                    _ui_rscanClearTone();
                    state.ui_screen = MAIN_VFO;
                    state.txDisable = false;
                    *sync_rtx = true;
                }
                else if(msg.keys & KEY_ESC)
                {
                    _ui_rscanLeaveRestore(sync_rtx);
                    ui_state.menu_selected = 3;
                    state.ui_screen = RANGE_SCAN_MENU;
                }
                break;
            #endif
            #ifdef CONFIG_MEMCH
            case CHEDIT_LIST:
                _ui_cheditListKeys(msg);
                break;
            case CHEDIT_ACTION:
                _ui_cheditActionKeys(msg, sync_rtx);
                break;
            case CHEDIT_FORM:
                _ui_cheditFormKeys(msg);
                break;
            #endif
            #ifdef CONFIG_FAST_COPY
            // Fast copy: green copies what was found, red stops
            case FAST_COPY:
                if(msg.long_press)
                    break;
                if(msg.keys & KEY_ENTER)
                {
                    struct fastCopyResult r;
                    fastCopy_get(&r);
                    if(r.state == FAST_COPY_FOUND)
                    {
                        _ui_fastCopyApply(sync_rtx);
                        fastCopy_stop();
                    }
                }
                else if(msg.keys & KEY_ESC)
                {
                    fastCopy_stop();
                    state.ui_screen = ui_state.last_main_state;
                }
                break;
            #endif
            #ifdef CONFIG_TETRA
            // The calls, heard and saved: Enter shows one in detail
            case TETRA_RECENT:
                _ui_callsKey(msg);
                break;
            // One call in detail: plays a saved one, holds its talkgroup
            case TETRA_RECENT_DETAIL:
                _ui_callDetailKey(msg);
                break;
            // TETRA field test: scrolls; Enter searches for the best signal
            case TETRA_FIELD_TEST:
                if(msg.long_press)
                    break;
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    if(ui_state.menu_selected > 0)
                        ui_state.menu_selected--;
                }
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                {
                    ui_state.menu_selected++;
                }
                else if(msg.keys & KEY_ENTER)
                {
                    tetraStatus_requestSearch();
                }
                else if(msg.keys & KEY_ESC)
                {
                    _ui_menuBack(MENU_TOP);
                }
                break;
            #endif
            case MENU_TOP:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(menu_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(menu_num);
                else if(msg.keys & KEY_ENTER)
                {
                    switch(ui_state.menu_selected)
                    {
#ifndef CONFIG_CHLIST
                        case M_BANK:
                            state.ui_screen = MENU_BANK;
                            break;
#endif
                        case M_CHANNEL:
                            state.ui_screen = MENU_CHANNEL;
                            ui_state.channel_mode = 0;
                            break;
                        case M_CONTACTS:
                            state.ui_screen = MENU_CONTACTS;
                            break;
#ifdef CONFIG_GPS
                        case M_GPS:
                            state.ui_screen = MENU_GPS;
                            break;
#endif
#ifdef CONFIG_BCAST_FM
                        case M_BCAST:
                            _ui_bcastOpen(sync_rtx);
                            break;
#endif
#ifdef CONFIG_SPECTRUM
                        case M_SPECTRUM:
                            // The first time, around the frequency in use
                            if(ui_state.spec_center == 0)
                                ui_state.spec_center = state.channel.rx_frequency;
                            state.ui_screen = SPECTRUM_MENU;
                            break;
#endif
#ifdef CONFIG_APRS
                        case M_APRS:
                            state.ui_screen = APRS_MENU;
                            break;
#endif
                        case M_DUALWATCH:
                            state.ui_screen = DW_MENU;
                            break;
#ifdef CONFIG_SCAN
                        case M_RANGE_SCAN:
                            if(state.settings.scanRangeLo == 0)
                                state.settings.scanRangeLo = 144000000U;
                            if(state.settings.scanRangeHi == 0)
                                state.settings.scanRangeHi = 148000000U;
                            if(state.settings.scanRangeStep >= n_freq_steps)
                                state.settings.scanRangeStep = 4;
                            state.ui_screen = RANGE_SCAN_MENU;
                            break;
#endif
#ifdef CONFIG_MEMCH
                        case M_CHEDIT:
                            ui_state.chedit_status[0] = '\0';
                            state.ui_screen = CHEDIT_LIST;
                            break;
#endif
#ifdef CONFIG_TETRA
                        case M_MESSAGES:
                            ui_state.msg_sel = 0;
                            state.ui_screen = TETRA_MESSAGES;
                            break;
                        case M_ACTIVITY:
                            ui_state.activity_sel = 0;
                            state.ui_screen = TETRA_ACTIVITY;
                            break;
#endif

                        case M_SETTINGS:
                            state.ui_screen = MENU_SETTINGS;
                            break;
                        case M_INFO:
                            state.ui_screen = MENU_INFO;
                            break;
#ifdef CONFIG_SELFTEST
                        case M_SELF_TEST:
                            _ui_selfTestOpen();
                            break;
#endif
#ifdef CONFIG_TETRA
                        case M_FIELD_TEST:
                            state.ui_screen = TETRA_FIELD_TEST;
                            break;
#endif
                        case M_ABOUT:
                            state.ui_screen = MENU_ABOUT;
                            break;
                    }
                    // Reset menu selection
                    ui_state.menu_selected = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(ui_state.last_main_state);
                break;
            // Zone menu screen
            case MENU_BANK:
            // Channel menu screen
            case MENU_CHANNEL:
            // Contacts menu screen
            case MENU_CONTACTS:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    // Using 1 as parameter disables menu wrap around
                    _ui_menuUp(1);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                {
                    if(state.ui_screen == MENU_BANK)
                    {
                        bankHdr_t bank;
                        // manu_selected is 0-based
                        // bank 0 means "All Channel" mode
                        // banks (1, n) are mapped to banks (0, n-1)
                        if(cps_readBankHeader(&bank, ui_state.menu_selected) != -1)
                            ui_state.menu_selected += 1;
                    }
                    else if(state.ui_screen == MENU_CHANNEL)
                    {
                        // The next mode, or the next channel of the mode
                        uint8_t next = ui_state.menu_selected + 1;
                        bool more = (ui_state.channel_mode == 0)
                                  ? (_ui_channelModeAt(next) >= 0)
                                  : (_ui_channelOfMode(ui_state.channel_mode - 1,
                                                       next) >= 0);
                        if(more)
                            ui_state.menu_selected = next;
                    }
                    else if(state.ui_screen == MENU_CONTACTS)
                    {
                        char name[CPS_STR_SIZE];
                        if(_ui_getContactName(name, sizeof(name),
                                              ui_state.menu_selected + 1) != -1)
                            ui_state.menu_selected += 1;
                    }
                }
                else if((state.ui_screen == MENU_CHANNEL)
                        && (ui_state.channel_mode != 0)
                        && !msg.long_press && input_isNumberPressed(msg))
                {
                    // A channel's number, typed: 1 then 2 within 1.5 s is 12
                    static uint16_t typed;
                    static long long typedAt;
                    long long now = getTick();
                    uint16_t digit = input_getPressedNumber(msg);
                    uint16_t n = (uint16_t)(typed * 10 + digit);
                    if((now - typedAt > 1500) || (n == 0) || (n > 255)
                       || (_ui_channelOfMode(ui_state.channel_mode - 1,
                                             (uint8_t)(n - 1)) < 0))
                        n = digit;
                    typedAt = now;
                    typed = n;
                    if((n > 0) && (_ui_channelOfMode(ui_state.channel_mode - 1,
                                                     (uint8_t)(n - 1)) >= 0))
                        ui_state.menu_selected = (uint8_t)(n - 1);
                }
                else if(msg.keys & KEY_ENTER)
                {
                    if(state.ui_screen == MENU_BANK)
                    {
                        bankHdr_t newbank;
                        int result = 0;
                        // If "All channels" is selected, load default bank
                        if(ui_state.menu_selected == 0)
                            state.bank_enabled = false;
                        else
                        {
                            state.bank_enabled = true;
                            result = cps_readBankHeader(&newbank, ui_state.menu_selected - 1);
                        }
                        if(result != -1)
                        {
                            state.bank = ui_state.menu_selected - 1;
                            // If we were in VFO mode, save VFO channel
                            if(ui_state.last_main_state == MAIN_VFO)
                                state.vfo_channel = state.channel;
                            // Load bank first channel
                            _ui_fsm_loadChannel(0, sync_rtx);
                            // Switch to MEM screen
                            state.ui_screen = MAIN_MEM;
                        }
                    }
                    if(state.ui_screen == MENU_CHANNEL
                       && ui_state.channel_mode == 0)
                    {
                        // A mode picked: its channels
                        int mode = _ui_channelModeAt(ui_state.menu_selected);
                        if(mode >= 0)
                        {
                            ui_state.channel_mode = (uint8_t)mode + 1;
                            ui_state.menu_selected = 0;
                        }
                    }
                    else if(state.ui_screen == MENU_CHANNEL)
                    {
                        int idx = _ui_channelOfMode(ui_state.channel_mode - 1,
                                                    ui_state.menu_selected);
                        if(idx >= 0)
                        {
                            // If we were in VFO mode, save VFO channel
                            if(ui_state.last_main_state == MAIN_VFO)
                                state.vfo_channel = state.channel;
                            _ui_fsm_loadChannel(idx, sync_rtx);
                            // Switch to MEM screen
                            state.ui_screen = MAIN_MEM;
                        }
                    }
#if defined(CONFIG_CHLIST) && defined(CONFIG_DMR_TX)
                    if(state.ui_screen == MENU_CONTACTS)
                    {
                        // A DMR contact picked: the talkgroup called
                        uint32_t id;
                        const char *name;
                        if(chlist_dmrContact(ui_state.menu_selected, &id,
                                             &name))
                        {
                            state.settings.dmrTxTg = id;
                            *sync_rtx = true;
                            _ui_menuBack(ui_state.last_main_state);
                        }
                    }
#endif
                }
                else if(msg.keys & KEY_ESC)
                {
                    // From a mode's channels back to the modes
                    if(state.ui_screen == MENU_CHANNEL
                       && ui_state.channel_mode != 0)
                    {
                        ui_state.menu_selected = (uint8_t)
                            _ui_channelModeIndex(ui_state.channel_mode - 1);
                        ui_state.channel_mode = 0;
                    }
                    else
                        _ui_menuBack(MENU_TOP);
                }
                break;
#ifdef CONFIG_GPS
            // GPS menu screen
            case MENU_GPS:
                if ((msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                {// quick press repeat vp, long press summary.
                    if (msg.long_press)
                        vp_announceGPSInfo(vpGPSAll);
                    else
                        vp_replayLastPrompt();
                    f1Handled = true;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
#endif
            // Settings menu screen
            case MENU_SETTINGS:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_num);
                else if(msg.keys & KEY_ENTER)
                {

                    switch(_ui_settingsItemAt(ui_state.menu_selected,
                                              state.channel.mode))
                    {
                        case S_DISPLAY:
                            state.ui_screen = SETTINGS_DISPLAY;
                            break;
#ifdef CONFIG_RTC
                        case S_TIMEDATE:
                            state.ui_screen = SETTINGS_TIMEDATE;
                            break;
#endif
#ifdef CONFIG_GPS
                        case S_GPS:
                            state.ui_screen = SETTINGS_GPS;
                            break;
#endif
                        case S_RADIO:
                            state.ui_screen = SETTINGS_RADIO;
                            break;
                        case S_REPEATER:
                            state.ui_screen = SETTINGS_REPEATER;
                            break;
#ifdef CONFIG_M17
                        case S_M17:
                            state.ui_screen = SETTINGS_M17;
                            break;
#endif
                        case S_FM:
                            state.ui_screen = SETTINGS_FM;
                            break;

#ifdef CONFIG_TETRA
                        case S_TETRA:
                            state.ui_screen = SETTINGS_TETRA;
                            break;
#endif
#ifdef CONFIG_DMR_RX
                        case S_DMR:
                            state.ui_screen = SETTINGS_DMR;
                            break;
#endif
#ifdef CONFIG_NXDN_RX
                        case S_NXDN:
                            state.ui_screen = SETTINGS_NXDN;
                            break;
#endif
#ifdef CONFIG_P25
                        case S_P25:
                            state.ui_screen = SETTINGS_P25;
                            break;
#endif
#ifdef CONFIG_YSF
                        case S_YSF:
                            state.ui_screen = SETTINGS_YSF;
                            break;
#endif
#ifdef CONFIG_DSTAR
                        case S_DSTAR:
                            state.ui_screen = SETTINGS_DSTAR;
                            break;
#endif
                        case S_ACCESSIBILITY:
                            state.ui_screen = SETTINGS_ACCESSIBILITY;
                            break;
                        case S_RESET2DEFAULTS:
                            state.ui_screen = SETTINGS_RESET2DEFAULTS;
                            break;
                        default:
                            state.ui_screen = MENU_SETTINGS;
                    }
                    // Reset menu selection
                    ui_state.menu_selected = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            // Flash backup and restore menu screen
            case MENU_BACKUP_RESTORE:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_num);
                else if(msg.keys & KEY_ENTER)
                {

                    switch(ui_state.menu_selected)
                    {
                        case BR_BACKUP:
                            state.ui_screen = MENU_BACKUP;
                            break;
                        case BR_RESTORE:
                            state.ui_screen = MENU_RESTORE;
                            break;
                        default:
                            state.ui_screen = MENU_BACKUP_RESTORE;
                    }
                    // Reset menu selection
                    ui_state.menu_selected = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            case MENU_BACKUP:
            case MENU_RESTORE:
                if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            // Info menu screen
            case MENU_INFO:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(info_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(info_num);
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            // About screen, scroll without rollover
            case MENU_ABOUT:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    if(ui_state.menu_selected > 0)
                        ui_state.menu_selected -= 1;
                }
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    ui_state.menu_selected += 1;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
#ifdef CONFIG_RTC
            // Time&Date settings screen
            case SETTINGS_TIMEDATE:
                if(msg.keys & KEY_ENTER)
                {
                    // Switch to set Time&Date mode
                    state.ui_screen = SETTINGS_TIMEDATE_SET;
                    // Reset input position and selection
                    ui_state.input_position = 0;
                    memset(&ui_state.new_timedate, 0, sizeof(datetime_t));
                    vp_announceBuffer(&currentLanguage->timeAndDate,
                                      true, false, "dd/mm/yy");
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
            // Time&Date settings screen, edit mode
            case SETTINGS_TIMEDATE_SET:
                if(msg.keys & KEY_ENTER)
                {
                    // Save time only if all digits have been inserted
                    if(ui_state.input_position < TIMEDATE_DIGITS)
                        break;
                    // Return to Time&Date menu, saving values
                    // NOTE: The user inserted a local time, we must save an UTC time
                    datetime_t utc_time = localTimeToUtc(ui_state.new_timedate,
                                                         state.settings.utc_timezone);
                    platform_setTime(utc_time);
                    state.time = utc_time;
                    vp_announceSettingsTimeDate();
                    state.ui_screen = SETTINGS_TIMEDATE;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(SETTINGS_TIMEDATE);
                else if(input_isNumberPressed(msg))
                {
                    // Discard excess digits
                    if(ui_state.input_position > TIMEDATE_DIGITS)
                        break;
                    ui_state.input_position += 1;
                    ui_state.input_number = input_getPressedNumber(msg);
                    _ui_timedate_add_digit(&ui_state.new_timedate, ui_state.input_position,
                                            ui_state.input_number);
                }
                break;
#endif
            case SETTINGS_DISPLAY:
                if(msg.keys & KEY_LEFT || (ui_state.edit_mode &&
                   (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)))
                {
                    switch(ui_state.menu_selected)
                    {
#ifdef CONFIG_SCREEN_BRIGHTNESS
                        case D_BRIGHTNESS:
                            _ui_changeBrightness(-5);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.brightness);
                            break;
#endif
#ifdef CONFIG_SCREEN_CONTRAST
                        case D_CONTRAST:
                            _ui_changeContrast(-4);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.contrast);
                            break;
#endif
                        case D_TIMER:
                            _ui_changeTimer(-1);
                            vp_announceDisplayTimer();
                            break;
                        case D_DIM_TIMER:
                            _ui_changeDimTimer(-1);
                            break;
                        case D_DIM_LEVEL:
                            _ui_changeDimLevel(-1);
                            break;
                        case D_BATTERY:
                            state.settings.batteryStyle =
                                (state.settings.batteryStyle + 3) % 4;
                            break;
                        default:
                            state.ui_screen = SETTINGS_DISPLAY;
                    }
                }
                else if(msg.keys & KEY_RIGHT || (ui_state.edit_mode &&
                        (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                {
                    switch(ui_state.menu_selected)
                    {
#ifdef CONFIG_SCREEN_BRIGHTNESS
                        case D_BRIGHTNESS:
                            _ui_changeBrightness(+5);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.brightness);
                            break;
#endif
#ifdef CONFIG_SCREEN_CONTRAST
                        case D_CONTRAST:
                            _ui_changeContrast(+4);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.contrast);
                            break;
#endif
                        case D_TIMER:
                            _ui_changeTimer(+1);
                            vp_announceDisplayTimer();
                            break;
                        case D_DIM_TIMER:
                            _ui_changeDimTimer(+1);
                            break;
                        case D_DIM_LEVEL:
                            _ui_changeDimLevel(+1);
                            break;
                        case D_BATTERY:
                            state.settings.batteryStyle =
                                (state.settings.batteryStyle + 1) % 4;
                            break;
                        default:
                            state.ui_screen = SETTINGS_DISPLAY;
                    }
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(display_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(display_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#ifdef CONFIG_GPS
            case SETTINGS_GPS:
                if(msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                   (ui_state.edit_mode &&
                   (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT ||
                    msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                {
                    switch(ui_state.menu_selected)
                    {
                        case G_ENABLED:
                            if(state.settings.gps_enabled)
                                state.settings.gps_enabled = 0;
                            else
                                state.settings.gps_enabled = 1;
                            vp_announceSettingsOnOffToggle(&currentLanguage->gpsEnabled,
                                                           queueFlags,
                                                           state.settings.gps_enabled);
                            break;
#ifdef CONFIG_RTC
                        case G_SET_TIME:
                            state.settings.gpsSetTime = !state.settings.gpsSetTime;
                            vp_announceSettingsOnOffToggle(&currentLanguage->gpsSetTime,
                                                           queueFlags,
                                                           state.settings.gpsSetTime);
                            break;
                        case G_TIMEZONE:
                            if(msg.keys & KEY_LEFT || msg.keys & KEY_DOWN ||
                               msg.keys & KNOB_LEFT)
                                state.settings.utc_timezone -= 1;
                            else if(msg.keys & KEY_RIGHT || msg.keys & KEY_UP ||
                                    msg.keys & KNOB_RIGHT)
                                state.settings.utc_timezone += 1;
                            vp_announceTimeZone(state.settings.utc_timezone, queueFlags);
                            break;
#endif
                        default:
                            state.ui_screen = SETTINGS_GPS;
                    }
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_gps_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_gps_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#endif
            // Radio and Repeater settings
            case SETTINGS_RADIO:
            case SETTINGS_REPEATER:
            {
                uint8_t item = _ui_radioItemAt(state.ui_screen,
                                               ui_state.menu_selected);
                // If the entry is selected with enter we are in edit_mode
                if (ui_state.edit_mode)
                {
                    switch(item)
                    {
                        case R_OFFSET:
                            // Handle offset frequency input
#if defined(CONFIG_UI_NO_KEYBOARD)
                            if(msg.long_press && msg.keys & KEY_ENTER)
                            {
                                // Long press on CONFIG_UI_NO_KEYBOARD causes digits to advance by one
                                ui_state.new_offset /= 10;
#else
                            if(msg.keys & KEY_ENTER)
                            {
#endif
                                // Apply new offset if it is within the hardware
                                // limits of the radio
                                freq_t new_freq = state.channel.rx_frequency + ui_state.new_offset;
                                if (_ui_freq_check_limits(new_freq))
                                {
                                    state.channel.tx_frequency = new_freq;
                                    vp_queueStringTableEntry(&currentLanguage->offset);
                                    vp_queueFrequency(ui_state.new_offset);
                                    ui_state.edit_mode = false;
                                }
                            }
                            else
                            if(msg.keys & KEY_ESC)
                            {
                                // Announce old frequency offset
                                vp_queueStringTableEntry(&currentLanguage->offset);
                                vp_queueFrequency((int32_t)state.channel.tx_frequency - (int32_t)state.channel.rx_frequency);
                            }
                            else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                    msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            {
                                _ui_numberInputDel(&ui_state.new_offset);
                            }
#if defined(CONFIG_UI_NO_KEYBOARD)
                            else if(msg.keys & KNOB_LEFT || msg.keys & KNOB_RIGHT || msg.keys & KEY_ENTER)
#else
                            else if(input_isNumberPressed(msg))
#endif
                            {
                                _ui_numberInputKeypad(&ui_state.new_offset, msg);
                                ui_state.input_position += 1;
                            }
                            else if (msg.long_press && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                            {
                                vp_queueFrequency(ui_state.new_offset);
                                f1Handled=true;
                            }
                            break;
                        case R_DIRECTION:
                            if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                               msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                               msg.keys & KNOB_LEFT || msg.keys & KNOB_RIGHT)
                            {
                                // Invert frequency offset direction
                                if (state.channel.tx_frequency >= state.channel.rx_frequency)
                                    state.channel.tx_frequency -= 2 * ((int32_t)state.channel.tx_frequency - (int32_t)state.channel.rx_frequency);
                                else // Switch to positive offset
                                    state.channel.tx_frequency -= 2 * ((int32_t)state.channel.tx_frequency - (int32_t)state.channel.rx_frequency);
                            }
                            break;
                        case R_STEP:
                            if (msg.keys & KEY_UP || msg.keys & KEY_RIGHT || msg.keys & KNOB_RIGHT)
                            {
                                // Cycle over the available frequency steps
                                state.step_index++;
                                state.step_index %= n_freq_steps;
                            }
                            else if(msg.keys & KEY_DOWN || msg.keys & KEY_LEFT || msg.keys & KNOB_LEFT)
                            {
                                state.step_index += n_freq_steps;
                                state.step_index--;
                                state.step_index %= n_freq_steps;
                            }
                            break;
                        default:
                            if(msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT |
                                           KEY_RIGHT | KNOB_LEFT | KNOB_RIGHT))
                            {
                                int step = (msg.keys & (KEY_UP | KEY_RIGHT |
                                                        KNOB_RIGHT)) ? 1 : -1;
                                _ui_changeRadioSetting(item, step);
                            }
                    }
                    // If ENTER or ESC are pressed, exit edit mode, R_OFFSET is managed separately
                    if((item != R_OFFSET && msg.keys & KEY_ENTER) || msg.keys & KEY_ESC)
                        ui_state.edit_mode = false;
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(_ui_radioRows(state.ui_screen));
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(_ui_radioRows(state.ui_screen));
                else if(msg.keys & KEY_ENTER) {
                    ui_state.edit_mode = true;
                    // If we are entering R_OFFSET clear temp offset
                    if (item == R_OFFSET)
                        ui_state.new_offset = 0;
                    // Reset input position
                    ui_state.input_position = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
            }
#ifdef CONFIG_M17
            // M17 Settings
            case SETTINGS_M17:
                if(ui_state.edit_mode)
                {
                    switch (ui_state.menu_selected)
                    {
                        case M17_CALLSIGN:
                            // Handle text input for M17 callsign
                            if(msg.keys & KEY_ENTER)
                            {
                                _ui_textInputConfirm(ui_state.new_callsign);
                                // Save selected callsign and disable input mode
                                strncpy(state.settings.callsign, ui_state.new_callsign, 10);
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->callsign,
                                                  false, true, state.settings.callsign);
                            }
                            else if(msg.keys & KEY_ESC)
                            {
                                // Discard selected callsign and disable input mode
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->callsign,
                                                  false, true, state.settings.callsign);
                            }
                            else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                     msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            {
                                _ui_textInputDel(ui_state.new_callsign);
                            }
                            else if(input_isCharPressed(msg))
                            {
                                _ui_textInputKeypad(ui_state.new_callsign, 9, msg, true);
                            }
                            else if (msg.long_press && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                            {
                                vp_announceBuffer(&currentLanguage->callsign,
                                                  true, true, ui_state.new_callsign);
                                f1Handled=true;
                            }
                            break;
                        case M17_METATEXT:
                            // Handle text input for the M17 meta text
                            if(msg.keys & KEY_ENTER)
                            {
                                _ui_textInputConfirm(ui_state.new_meta_text);
                                // Save selected message and disable input mode
                                strncpy(state.settings.M17_meta_text, ui_state.new_meta_text, 52);
                                ui_state.edit_meta_text = false;
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->metaText,
                                                  false, true, state.settings.M17_meta_text);
                            }
                            else if(msg.keys & KEY_ESC)
                            {
                                // Discard selected message and disable input mode
                                ui_state.edit_meta_text = false;
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->metaText,
                                                  false, true, state.settings.M17_meta_text);
                            }
                            else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                     msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            {
                                _ui_textInputDel(ui_state.new_meta_text);
                            }
                            else if(input_isCharPressed(msg))
                            {
                                _ui_textInputKeypad(ui_state.new_meta_text, 52, msg, false);
                            }
                            else if (msg.long_press && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                            {
                                vp_announceBuffer(&currentLanguage->metaText,
                                                  true, true, ui_state.new_meta_text);
                                f1Handled=true;
                            }
                            break;
                        case M17_CAN:
                            if(msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                                _ui_changeM17Can(-1);
                            else if(msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                                _ui_changeM17Can(+1);
                            else if(msg.keys & KEY_ENTER)
                                ui_state.edit_mode = !ui_state.edit_mode;
                            else if(msg.keys & KEY_ESC)
                                ui_state.edit_mode = false;
                            break;
                        case M17_CAN_RX:
                            if(msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                                (ui_state.edit_mode &&
                                 (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT ||
                                  msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                            {
                                state.settings.m17_can_rx =
                                    !state.settings.m17_can_rx;
                            }
                            else if(msg.keys & KEY_ENTER)
                                ui_state.edit_mode = !ui_state.edit_mode;
                            else if(msg.keys & KEY_ESC)
                                ui_state.edit_mode = false;
                            break;
#ifdef CONFIG_TETRA_CALLREC
                        case M17_SAVE_CALLS:
                            if(msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                                (ui_state.edit_mode &&
                                 (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT ||
                                  msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                                _ui_toggleSaveMode(OPMODE_M17);
                            else if(msg.keys & KEY_ENTER)
                                ui_state.edit_mode = !ui_state.edit_mode;
                            else if(msg.keys & KEY_ESC)
                                ui_state.edit_mode = false;
#endif
                    }
                }
                else
                {
                    if(msg.keys & KEY_ENTER)
                    {
                        // Enable edit mode
                        ui_state.edit_mode = true;

                        // If callsign input, reset text input variables
                        if(ui_state.menu_selected == M17_CALLSIGN)
                        {
                            _ui_textInputReset(ui_state.new_callsign,
                                    sizeof(ui_state.new_callsign));
                            vp_announceBuffer(&currentLanguage->callsign,
                                            true, true, ui_state.new_callsign);
                        }
                        // If message input, reset text input variables
                        if(ui_state.menu_selected == M17_METATEXT)
                        {
                            //   ui_state.edit_mode = false;
                            ui_state.edit_meta_text = true;
                            _ui_textInputReset(ui_state.new_meta_text,
                                    sizeof(ui_state.new_meta_text));
                            vp_announceBuffer(&currentLanguage->metaText,
                                            true, true, ui_state.new_meta_text);
                        }
                    }
                    else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                        _ui_menuUp(settings_m17_num);
                    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                        _ui_menuDown(settings_m17_num);
                    else if((msg.keys & KEY_RIGHT) && (ui_state.menu_selected == M17_CAN))
                            _ui_changeM17Can(+1);
                    else if((msg.keys & KEY_LEFT)  && (ui_state.menu_selected == M17_CAN))
                            _ui_changeM17Can(-1);
                    else if(msg.keys & KEY_ESC)
                    {
                        *sync_rtx = true;
                        _ui_menuBack(MENU_SETTINGS);
                    }
                }
                break;
#endif
#ifdef CONFIG_MEMCH
            // Memory: choose a slot, then save, rename or delete
            case SETTINGS_MEMORY:
                _ui_memoryKeys(msg, sync_rtx);
                break;
#endif
            // FM settings: Enter, then Up / Down change the value
            case SETTINGS_FM:
                if(ui_state.edit_mode &&
                   (msg.keys & (KEY_UP | KEY_DOWN | KNOB_LEFT | KNOB_RIGHT |
                                KEY_LEFT | KEY_RIGHT)))
                {
                    int step = (msg.keys & (KEY_UP | KNOB_RIGHT | KEY_RIGHT))
                             ? 1 : -1;
                    _ui_changeFmSetting(ui_state.menu_selected, step);
                    *sync_rtx = true;
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_fm_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_fm_num);
                else if((msg.keys & KEY_ENTER) && !ui_state.edit_mode
                        && ((ui_state.menu_selected == FM_TX_TONE)
                            || (ui_state.menu_selected == FM_RX_TONE)))
                    _ui_tonePickOpen(ui_state.menu_selected == FM_TX_TONE);
#ifdef CONFIG_MEMCH
                else if((msg.keys & KEY_ENTER) && !ui_state.edit_mode
                        && (ui_state.menu_selected == FM_MEMORY))
                    _ui_memoryOpen();
#endif
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                {
                    if(ui_state.edit_mode)
                        ui_state.edit_mode = false;
                    else
                        _ui_menuBack(MENU_SETTINGS);
                }
                break;

            case TONE_PICK:
                _ui_tonePickKey(msg, sync_rtx);
                break;

            #ifdef CONFIG_BCAST_FM
            case BCAST_FM:
                _ui_bcastKey(msg);
                break;
            #endif


            #ifdef CONFIG_TETRA
            // Messages: up / down select, green opens one, red goes back
            case TETRA_MESSAGES:
            case TETRA_MESSAGE:
            {
                uint8_t count = tetraStatus_messageCount();
                if(msg.long_press || msg.keys == 0)
                    break;
                if(msg.keys & (KEY_UP | KNOB_LEFT))
                {
                    if(ui_state.msg_sel > 0)
                        ui_state.msg_sel--;
                }
                else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
                {
                    if(ui_state.msg_sel + 1 < count)
                        ui_state.msg_sel++;
                }
                else if((msg.keys & KEY_ENTER) && count > 0
                        && state.ui_screen == TETRA_MESSAGES)
                    state.ui_screen = TETRA_MESSAGE;
                else if(msg.keys & KEY_ESC)
                {
                    if(state.ui_screen == TETRA_MESSAGE)
                        state.ui_screen = TETRA_MESSAGES;
                    else
                        _ui_menuBack(MENU_TOP);
                }
                break;
            }

            // Activity: up / down select, green shows one, red goes back
            case TETRA_ACTIVITY:
            case TETRA_ACTIVITY_DETAIL:
            {
                uint8_t count = tetraStatus_activityCount();
                if(msg.long_press || msg.keys == 0)
                    break;
                if(msg.keys & (KEY_UP | KNOB_LEFT))
                {
                    if(ui_state.activity_sel > 0)
                        ui_state.activity_sel--;
                }
                else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
                {
                    if(ui_state.activity_sel + 1 < count)
                        ui_state.activity_sel++;
                }
                else if((msg.keys & KEY_ENTER) && count > 0
                        && state.ui_screen == TETRA_ACTIVITY)
                    state.ui_screen = TETRA_ACTIVITY_DETAIL;
                else if(msg.keys & KEY_ESC)
                {
                    if(state.ui_screen == TETRA_ACTIVITY_DETAIL)
                        state.ui_screen = TETRA_ACTIVITY;
                    else
                        _ui_menuBack(MENU_TOP);
                }
                break;
            }
            #endif

            case SETTINGS_ACCESSIBILITY:
                if(msg.keys & KEY_LEFT || (ui_state.edit_mode &&
                   (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)))
                {
                    switch(ui_state.menu_selected)
                    {
                        case A_MACRO_LATCH:
                            _ui_changeMacroLatch(false);
                            break;
                        case A_LEVEL:
                            _ui_changeVoiceLevel(-1);
                            break;
                        case A_PHONETIC:
                            _ui_changePhoneticSpell(false);
                            break;
                        default:
                            state.ui_screen = SETTINGS_ACCESSIBILITY;
                    }
                }
                else if(msg.keys & KEY_RIGHT || (ui_state.edit_mode &&
                        (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                {
                    switch(ui_state.menu_selected)
                    {
                        case A_MACRO_LATCH:
                            _ui_changeMacroLatch(true);
                            break;
                        case A_LEVEL:
                            _ui_changeVoiceLevel(1);
                            break;
                        case A_PHONETIC:
                            _ui_changePhoneticSpell(true);
                            break;
                        default:
                            state.ui_screen = SETTINGS_ACCESSIBILITY;
                    }
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_accessibility_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_accessibility_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#ifdef CONFIG_TETRA
            // TETRA settings: Enter, then Up / Down switch on and off
            case SETTINGS_TETRA:
                if(ui_state.edit_mode &&
                   (msg.keys & (KEY_UP | KEY_DOWN | KNOB_LEFT | KNOB_RIGHT |
                                KEY_LEFT | KEY_RIGHT)))
                {
                    bool on = (msg.keys & (KEY_UP | KNOB_RIGHT | KEY_RIGHT)) != 0;
                    _ui_changeTetraSetting(ui_state.menu_selected, on);
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_tetra_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_tetra_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#endif
#ifdef CONFIG_DMR_RX
            // DMR settings: Enter, then Up / Down change the value
            case SETTINGS_DMR:
                if(ui_state.edit_mode &&
                   (msg.keys & (KEY_UP | KEY_DOWN | KNOB_LEFT | KNOB_RIGHT |
                                KEY_LEFT | KEY_RIGHT)))
                {
                    int step = (msg.keys & (KEY_UP | KNOB_RIGHT | KEY_RIGHT))
                             ? 1 : -1;
                    _ui_changeDmrSetting(ui_state.menu_selected, step);
                    *sync_rtx = true;
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_dmr_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_dmr_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#endif
#ifdef CONFIG_NXDN_RX
            // NXDN settings: Enter, then Up / Down change the value
            case SETTINGS_NXDN:
                if(ui_state.edit_mode &&
                   (msg.keys & (KEY_UP | KEY_DOWN | KNOB_LEFT | KNOB_RIGHT |
                                KEY_LEFT | KEY_RIGHT)))
                {
                    int step = (msg.keys & (KEY_UP | KNOB_RIGHT | KEY_RIGHT))
                             ? 1 : -1;
                    _ui_changeNxdnSetting(ui_state.menu_selected, step);
                    *sync_rtx = true;
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_nxdn_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_nxdn_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#endif
#ifdef CONFIG_P25
            // P25 settings: Enter opens hex input for NAC / TX NAC, or Up/Down
            // edits the selected setting
            case SETTINGS_P25:
                if(ui_state.edit_mode &&
                   (ui_state.menu_selected == P25_S_NAC
#ifdef CONFIG_P25_TX
                    || ui_state.menu_selected == P25_S_TX_NAC
#endif
                   ))
                {
                    if(msg.keys & KEY_ENTER)
                    {
                        _ui_textInputConfirm(ui_state.new_callsign);
                        if(strcmp(ui_state.new_callsign, "_") == 0)
                            ui_state.new_callsign[0] = '\0';
                        if(ui_state.new_callsign[0] == '\0')
                        {
                            if(ui_state.menu_selected == P25_S_NAC)
                            {
                                state.settings.p25Nac = 0;
                                if(state.channel.mode == OPMODE_P25)
                                    state.channel.p25.rxNac = 0;
                                _ui_p25ApplySettings();
                            }
                        }
                        else
                        {
                            char *endp = NULL;
                            unsigned long v =
                                strtoul(ui_state.new_callsign, &endp, 16);
                            if(endp != ui_state.new_callsign && *endp == '\0'
                               && v <= 0x0FFFu)
                            {
                                if(ui_state.menu_selected == P25_S_NAC)
                                {
                                    state.settings.p25Nac = (uint16_t)(v + 1u);
                                    if(state.channel.mode == OPMODE_P25)
                                        state.channel.p25.rxNac = 0;
                                    _ui_p25ApplySettings();
                                }
#ifdef CONFIG_P25_TX
                                else
                                {
                                    state.settings.p25TxNac =
                                        (uint16_t)(v + 1u);
                                }
#endif
                            }
                        }
                        ui_state.edit_mode = false;
                        *sync_rtx = true;
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        ui_state.edit_mode = false;
                    }
                    else if(msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT))
                    {
                        _ui_textInputDel(ui_state.new_callsign);
                    }
                    else if(input_isCharPressed(msg))
                    {
                        _ui_textInputKeypad(ui_state.new_callsign, 3, msg,
                                            true);
                    }
                    break;
                }
                if(ui_state.edit_mode &&
                   (msg.keys & (KEY_UP | KEY_DOWN | KNOB_LEFT | KNOB_RIGHT |
                                KEY_LEFT | KEY_RIGHT)))
                {
                    int step = (msg.keys & (KEY_UP | KNOB_RIGHT | KEY_RIGHT))
                             ? 1 : -1;
                    _ui_changeP25Setting(ui_state.menu_selected, step);
                    *sync_rtx = true;
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_p25_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_p25_num);
                else if(msg.keys & KEY_ENTER)
                {
                    ui_state.edit_mode = !ui_state.edit_mode;
                    if(ui_state.edit_mode &&
                       (ui_state.menu_selected == P25_S_NAC
#ifdef CONFIG_P25_TX
                        || ui_state.menu_selected == P25_S_TX_NAC
#endif
                       ))
                    {
                        _ui_textInputReset(ui_state.new_callsign,
                                           sizeof(ui_state.new_callsign));
                    }
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#endif
#ifdef CONFIG_YSF
            // YSF settings: Enter, then Up / Down change the value, or keypad
            // text input for Callsign and Radio ID.
            case SETTINGS_YSF:
#ifdef CONFIG_YSF_TX
                if(ui_state.edit_mode &&
                   (ui_state.menu_selected == S_YSF_CALLSIGN ||
                    ui_state.menu_selected == S_YSF_RADIO_ID))
                {
                    uint8_t maxLen =
                        (ui_state.menu_selected == S_YSF_CALLSIGN) ? 9 : 5;
                    if(msg.keys & KEY_ENTER)
                    {
                        _ui_textInputConfirm(ui_state.new_callsign);
                        if(strcmp(ui_state.new_callsign, "_") == 0)
                            ui_state.new_callsign[0] = '\0';
                        if(ui_state.new_callsign[0] != '\0')
                        {
                            if(ui_state.menu_selected == S_YSF_CALLSIGN)
                            {
                                strncpy(state.settings.callsign,
                                        ui_state.new_callsign,
                                        sizeof(state.settings.callsign) - 1);
                                state.settings.callsign[sizeof(state.settings.callsign) - 1] = '\0';
                            }
                            else
                            {
                                strncpy(state.settings.ysfRadioId,
                                        ui_state.new_callsign,
                                        sizeof(state.settings.ysfRadioId) - 1);
                                state.settings.ysfRadioId[sizeof(state.settings.ysfRadioId) - 1] = '\0';
                            }
                        }
                        ui_state.edit_mode = false;
                        *sync_rtx = true;
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        ui_state.edit_mode = false;
                    }
                    else if(msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT))
                    {
                        _ui_textInputDel(ui_state.new_callsign);
                    }
                    else if(input_isCharPressed(msg))
                    {
                        _ui_textInputKeypad(ui_state.new_callsign, maxLen,
                                            msg, true);
                    }
                    break;
                }
#endif
                if(ui_state.edit_mode &&
                   (msg.keys & (KEY_UP | KEY_DOWN | KNOB_LEFT | KNOB_RIGHT |
                                KEY_LEFT | KEY_RIGHT)))
                {
                    int step = (msg.keys & (KEY_UP | KNOB_RIGHT | KEY_RIGHT))
                             ? 1 : -1;
                    _ui_changeYsfSetting(ui_state.menu_selected, step);
                    *sync_rtx = true;
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_ysf_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_ysf_num);
                else if(msg.keys & KEY_ENTER)
                {
                    ui_state.edit_mode = !ui_state.edit_mode;
#ifdef CONFIG_YSF_TX
                    if(ui_state.edit_mode &&
                       (ui_state.menu_selected == S_YSF_CALLSIGN ||
                        ui_state.menu_selected == S_YSF_RADIO_ID))
                    {
                        _ui_textInputReset(ui_state.new_callsign,
                                           sizeof(ui_state.new_callsign));
                    }
#endif
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#endif
#ifdef CONFIG_DSTAR
            // D-STAR settings: UR, RPT1, RPT2 keypad input and Power
            case SETTINGS_DSTAR:
#ifdef CONFIG_DSTAR_TX
                if(ui_state.edit_mode &&
                   (ui_state.menu_selected == S_DSTAR_UR ||
                    ui_state.menu_selected == S_DSTAR_RPT1 ||
                    ui_state.menu_selected == S_DSTAR_RPT2))
                {
                    if(msg.keys & KEY_ENTER)
                    {
                        _ui_textInputConfirm(ui_state.new_callsign);
                        if(strcmp(ui_state.new_callsign, "_") == 0)
                            ui_state.new_callsign[0] = '\0';
                        if(ui_state.menu_selected == S_DSTAR_UR)
                        {
                            if(ui_state.new_callsign[0] == '\0')
                                strncpy(state.settings.dstarTxUr, "CQCQCQ",
                                        sizeof(state.settings.dstarTxUr) - 1);
                            else
                                strncpy(state.settings.dstarTxUr,
                                        ui_state.new_callsign,
                                        sizeof(state.settings.dstarTxUr) - 1);
                            state.settings.dstarTxUr[sizeof(state.settings.dstarTxUr) - 1] = '\0';
                        }
                        else if(ui_state.menu_selected == S_DSTAR_RPT1)
                        {
                            strncpy(state.settings.dstarTxRpt1,
                                    ui_state.new_callsign,
                                    sizeof(state.settings.dstarTxRpt1) - 1);
                            state.settings.dstarTxRpt1[sizeof(state.settings.dstarTxRpt1) - 1] = '\0';
                        }
                        else
                        {
                            strncpy(state.settings.dstarTxRpt2,
                                    ui_state.new_callsign,
                                    sizeof(state.settings.dstarTxRpt2) - 1);
                            state.settings.dstarTxRpt2[sizeof(state.settings.dstarTxRpt2) - 1] = '\0';
                        }
                        ui_state.edit_mode = false;
                        *sync_rtx = true;
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        ui_state.edit_mode = false;
                    }
                    else if(msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT))
                    {
                        _ui_textInputDel(ui_state.new_callsign);
                    }
                    else if(input_isCharPressed(msg))
                    {
                        _ui_textInputKeypad(ui_state.new_callsign, 8,
                                            msg, true);
                    }
                    break;
                }
                if(ui_state.edit_mode &&
                   (msg.keys & (KEY_UP | KEY_DOWN | KNOB_LEFT | KNOB_RIGHT |
                                KEY_LEFT | KEY_RIGHT)))
                {
                    int step = (msg.keys & (KEY_UP | KNOB_RIGHT | KEY_RIGHT))
                             ? 1 : -1;
                    _ui_changeDstarSetting(ui_state.menu_selected, step);
                    *sync_rtx = true;
                }
                else
#endif
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_dstar_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_dstar_num);
                else if(msg.keys & KEY_ENTER)
                {
#ifdef CONFIG_DSTAR_TX
                    ui_state.edit_mode = !ui_state.edit_mode;
                    if(ui_state.edit_mode &&
                       (ui_state.menu_selected == S_DSTAR_UR ||
                        ui_state.menu_selected == S_DSTAR_RPT1 ||
                        ui_state.menu_selected == S_DSTAR_RPT2))
                    {
                        _ui_textInputReset(ui_state.new_callsign,
                                           sizeof(ui_state.new_callsign));
                    }
#endif
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#endif
            case SETTINGS_RESET2DEFAULTS:
                if(! ui_state.edit_mode){
                    //require a confirmation ENTER, then another
                    //edit_mode is slightly misused to allow for this
                    if(msg.keys & KEY_ENTER)
                    {
                        ui_state.edit_mode = true;
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        _ui_menuBack(MENU_SETTINGS);
                    }
                } else {
                    if(msg.keys & KEY_ENTER)
                    {
                        ui_state.edit_mode = false;
                        state_resetSettingsAndVfo();
#ifdef CONFIG_TETRA
                        _ui_tetraApplySettings();
#endif
#ifdef CONFIG_DMR_RX
                        _ui_dmrApplySettings();
#endif
#ifdef CONFIG_P25
                        _ui_p25ApplySettings();
#endif
#ifdef CONFIG_YSF
                        _ui_ysfApplySettings();
#endif
#ifdef CONFIG_APRS
                        aprs_setFrequency(state.settings.aprsFreq);
#endif
                        _ui_menuBack(MENU_SETTINGS);
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        ui_state.edit_mode = false;
                        _ui_menuBack(MENU_SETTINGS);
                    }
                }
                break;
        }

        // Enable Tx only if in MAIN_VFO or MAIN_MEM states
        bool inMemOrVfo = (state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM);
        #ifdef CONFIG_BCAST_FM
        // The FM channel stays in use behind the broadcast radio
        inMemOrVfo = inMemOrVfo || (state.ui_screen == BCAST_FM);
        #endif
        if ((macro_menu == true) || ((inMemOrVfo == false) && (state.txDisable == false)))
        {
            state.txDisable = true;
            *sync_rtx = true;
        }
        if (!f1Handled && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
        {
            vp_replayLastPrompt();
        }
        else if ((priorUIScreen!=state.ui_screen) && state.settings.vpLevel > vpLow)
        {
            // When we switch to VFO or Channel screen, we need to announce it.
            // Likewise for information screens.
            // All other cases are handled as needed.
            vp_announceScreen(state.ui_screen);
        }
        // generic beep for any keydown if beep is enabled.
        // At vp levels higher than beep, keys will generate voice so no need
        // to beep or you'll get an unwanted click.
        if ((msg.keys &0xffff) && (state.settings.vpLevel == vpBeep))
            vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
        // If we exit and re-enter the same menu, we want to ensure it speaks.
        if (msg.keys & KEY_ESC)
            _ui_reset_menu_anouncement_tracking();
    }
    else if(event.type == EVENT_STATUS)
    {
#ifdef CONFIG_SCAN
        _ui_scanTick(now, sync_rtx);
        _ui_rscanTick(now, sync_rtx);
#endif
        _ui_dwTick(now, sync_rtx);
#ifdef CONFIG_APRS
        if(aprs_requested())
        {
            uint32_t iv = aprs_beaconIntervalMs(state.settings.aprsBeaconInt);
            if(iv > 0U)
            {
                if(ui_state.aprs_bcn_tick == 0)
                    ui_state.aprs_bcn_tick = now;
                else if((now - ui_state.aprs_bcn_tick) >= (long long)iv)
                    _ui_aprsSendBeacon(now);
            }
            if((ui_state.aprs_toast != NULL)
               && ((now - ui_state.aprs_toast_tick) >= 3000))
                ui_state.aprs_toast = NULL;
        }
#endif
        // Channel number typed and left: jump to it
        if(ui_state.ch_entry_digits > 0)
        {
            if(state.ui_screen != MAIN_MEM)
                _ui_chEntryCancel();
            else if(now - ui_state.ch_entry_tick >= CH_ENTRY_TIMEOUT_MS)
                _ui_chEntryConfirm(sync_rtx);
        }

#ifdef CONFIG_GPS
        if ((state.ui_screen == MENU_GPS) &&
            (!vp_isPlaying()) &&
            (state.settings.vpLevel > vpLow) &&
            (!txOngoing && !rtx_rxSquelchOpen()))
        {// automatically read speed and direction changes only!
            enum vpGPSInfoFlags whatChanged = GetGPSDirectionOrSpeedChanged();
            if (whatChanged != vpGPSNone)
                vp_announceGPSInfo(whatChanged);
        }
#endif //            CONFIG_GPS

        bool tetraCall = false;
        #ifdef CONFIG_TETRA
        // A TETRA call wakes the screen and keeps it on
        tetraCall = _ui_tetraCallActive();
        #endif
        #ifdef CONFIG_DMR_RX
        // So does a DMR call
        if(state.channel.mode == OPMODE_DMR)
        {
            struct dmrStatus ds;
            dmr_getStatus(&ds);
            for(int i = 0; i < 3; i++)
                tetraCall = tetraCall || ds.slot[i].active;
        }
        #endif
        #ifdef CONFIG_P25
        // So does a P25 call
        if(state.channel.mode == OPMODE_P25)
            tetraCall = tetraCall || p25Status_active();
        #endif
        #ifdef CONFIG_YSF
        // So does a YSF call
        if(state.channel.mode == OPMODE_YSF)
            tetraCall = tetraCall || ysf_statusActive();
        #endif
        #ifdef CONFIG_DSTAR
        // So does a D-STAR call
        if(state.channel.mode == OPMODE_DSTAR)
            tetraCall = tetraCall || dstarStatus_active();
        #endif

        bool watching = false;
        #ifdef CONFIG_SPECTRUM
        // The spectrum view keeps the screen on
        watching = (state.ui_screen == SPECTRUM);
        #endif
        #ifdef CONFIG_SCAN
        watching = watching || (state.ui_screen == RANGE_SCAN);
        #endif

        // VOX transmits without PTT
        if (rtx_getCurrentStatus().opStatus == TX)
            watching = true;

        if (txOngoing || rtx_rxSquelchOpen() || tetraCall || watching ||
            (state.volume != last_state.volume))
        {
            _ui_exitStandby(now);
            return;
        }

        if (_ui_checkStandby(now - last_event_tick))
        {
            _ui_enterStandby();
        }
        else if (_ui_checkDim(now - last_event_tick))
        {
            _ui_enterDim();
        }
    }
}

bool ui_updateGUI()
{
    if(redraw_needed == false)
        return false;

    if(!layout_ready)
    {
        _ui_calculateLayout(&layout);
        layout_ready = true;
    }
    // Draw current GUI page
    switch(last_state.ui_screen)
    {
        // VFO main screen
        case MAIN_VFO:
            _ui_drawMainVFO(&ui_state);
            break;
        // VFO frequency input screen
        case MAIN_VFO_INPUT:
            _ui_drawMainVFOInput(&ui_state);
            break;
        // MEM main screen
        case MAIN_MEM:
            _ui_drawMainMEM(&ui_state);
            break;
        // Top menu screen
        case MENU_TOP:
            _ui_drawMenuTop(&ui_state);
            break;
        // Zone menu screen
        case MENU_BANK:
            _ui_drawMenuBank(&ui_state);
            break;
        // Channel menu screen
        case MENU_CHANNEL:
            _ui_drawMenuChannel(&ui_state);
            break;
        // Contacts menu screen
        case MENU_CONTACTS:
            _ui_drawMenuContacts(&ui_state);
            break;
#ifdef CONFIG_GPS
        // GPS menu screen
        case MENU_GPS:
            _ui_drawMenuGPS();
            break;
#endif
        // Settings menu screen
        case MENU_SETTINGS:
            _ui_drawMenuSettings(&ui_state);
            break;
#ifdef CONFIG_TETRA
        // TETRA recent calls
        case TETRA_RECENT:
            _ui_drawTetraRecent(&ui_state);
            break;
        case TETRA_RECENT_DETAIL:
            _ui_drawTetraRecentDetail(&ui_state);
            break;
        case TETRA_FIELD_TEST:
            _ui_drawTetraFieldTest(&ui_state);
            break;
#endif
#ifdef UI_CALL_HISTORY
        case CALLS_MENU:
            _ui_drawCallsMenu(&ui_state);
            break;
#endif
#ifdef CONFIG_DMR_RX
        case DMR_RECENT:
            _ui_drawDmrRecent(&ui_state);
            break;
        case SETTINGS_DMR:
            _ui_drawSettingsDmr(&ui_state);
            break;
#endif
#ifdef CONFIG_NXDN_RX
        case SETTINGS_NXDN:
            _ui_drawSettingsNxdn(&ui_state);
            break;
#endif
#ifdef CONFIG_P25
        case P25_RECENT:
            _ui_drawP25Recent(&ui_state);
            break;
        case SETTINGS_P25:
            _ui_drawSettingsP25(&ui_state);
            break;
#endif
#ifdef CONFIG_YSF
        case YSF_RECENT:
            _ui_drawYsfRecent(&ui_state);
            break;
        case SETTINGS_YSF:
            _ui_drawSettingsYsf(&ui_state);
            break;
#endif
#ifdef CONFIG_DSTAR
        case DSTAR_RECENT:
            _ui_drawDstarRecent(&ui_state);
            break;
        case SETTINGS_DSTAR:
            _ui_drawSettingsDstar(&ui_state);
            break;
#endif
        case DW_MENU:
            _ui_drawDwMenu(&ui_state);
            break;
#ifdef CONFIG_SCAN
        case RANGE_SCAN_MENU:
            _ui_drawRangeScanMenu(&ui_state);
            break;
        case RANGE_SCAN:
            _ui_drawRangeScan(&ui_state);
            break;
#endif
#ifdef CONFIG_MEMCH
        case CHEDIT_LIST:
            _ui_drawCheditList(&ui_state);
            break;
        case CHEDIT_ACTION:
            _ui_drawCheditAction(&ui_state);
            break;
        case CHEDIT_FORM:
            _ui_drawCheditForm(&ui_state);
            break;
#endif
#ifdef CONFIG_FAST_COPY
        case FAST_COPY:
            _ui_drawFastCopy(&ui_state);
            break;
#endif
#ifdef CONFIG_SPECTRUM
        case SPECTRUM:
            _ui_drawSpectrum(&ui_state);
            break;
        case SPECTRUM_MENU:
            _ui_drawSpectrumMenu(&ui_state);
            break;
#endif
#ifdef CONFIG_APRS
        case APRS_MENU:
            _ui_drawAprsMenu(&ui_state);
            break;
        case APRS_LIST:
            _ui_drawAprsList(&ui_state);
            break;
        case APRS_DETAIL:
            _ui_drawAprsDetail(&ui_state);
            break;
#endif
        // Flash backup and restore screen
        case MENU_BACKUP_RESTORE:
            _ui_drawMenuBackupRestore(&ui_state);
            break;
        // Flash backup screen
        case MENU_BACKUP:
            _ui_drawMenuBackup(&ui_state);
            break;
        // Flash restore screen
        case MENU_RESTORE:
            _ui_drawMenuRestore(&ui_state);
            break;
        // Info menu screen
        case MENU_INFO:
            _ui_drawMenuInfo(&ui_state);
            break;
        // About menu screen
        case MENU_ABOUT:
            _ui_drawMenuAbout(&ui_state);
            break;
#ifdef CONFIG_RTC
        // Time&Date settings screen
        case SETTINGS_TIMEDATE:
            _ui_drawSettingsTimeDate();
            break;
        // Time&Date settings screen, edit mode
        case SETTINGS_TIMEDATE_SET:
            _ui_drawSettingsTimeDateSet(&ui_state);
            break;
#endif
        // Display settings screen
        case SETTINGS_DISPLAY:
            _ui_drawSettingsDisplay(&ui_state);
            break;
#ifdef CONFIG_GPS
        // GPS settings screen
        case SETTINGS_GPS:
            _ui_drawSettingsGPS(&ui_state);
            break;
#endif
#ifdef CONFIG_M17
        // M17 settings screen
        case SETTINGS_M17:
            _ui_drawSettingsM17(&ui_state);
            break;
#endif
        // FM settings screen
        case SETTINGS_FM:
            _ui_drawSettingsFM(&ui_state);
            break;
        case TONE_PICK:
            _ui_drawTonePick(&ui_state);
            break;
#ifdef CONFIG_BCAST_FM
        case BCAST_FM:
            _ui_drawBcast(&ui_state);
            break;
#endif
#ifdef CONFIG_TETRA
        case TETRA_MESSAGES:
            _ui_drawTetraMessages(&ui_state);
            break;
        case TETRA_MESSAGE:
            _ui_drawTetraMessage(&ui_state);
            break;
        case TETRA_ACTIVITY:
            _ui_drawTetraActivity(&ui_state);
            break;
        case TETRA_ACTIVITY_DETAIL:
            _ui_drawTetraActivityDetail(&ui_state);
            break;
#endif
#ifdef CONFIG_SELFTEST
        case SELF_TEST:
            _ui_drawSelfTest(&ui_state);
            break;
#endif
#ifdef CONFIG_MEMCH
        case SETTINGS_MEMORY:
            _ui_drawSettingsMemory(&ui_state);
            break;
#endif
#ifdef CONFIG_TETRA
        // TETRA settings screen
        case SETTINGS_TETRA:
            _ui_drawSettingsTetra(&ui_state);
            break;
#endif
        case SETTINGS_ACCESSIBILITY:
            _ui_drawSettingsAccessibility(&ui_state);
            break;
        // Screen to support resetting Settings and VFO to defaults
        case SETTINGS_RESET2DEFAULTS:
            _ui_drawSettingsReset2Defaults(&ui_state);
            break;
        // Screen to set frequency offset and step
        case SETTINGS_RADIO:
        case SETTINGS_REPEATER:
            _ui_drawSettingsRadio(&ui_state);
            break;
        // Low battery screen
        case LOW_BAT:
            _ui_drawLowBatteryScreen();
            break;
    }

#ifdef CONFIG_REPLAY
    // Instant replay playing: a banner over the top of the main screens
    bool replayHere = (state.ui_screen == MAIN_VFO)
                   || (state.ui_screen == MAIN_MEM);
    #ifdef CONFIG_BCAST_FM
    replayHere = replayHere || (state.ui_screen == BCAST_FM);
    #endif
    if(replayHere)
        _ui_drawReplay();
#endif

    // If MACRO menu is active draw it
    if(macro_menu)
    {
        _ui_drawDarkOverlay();
        _ui_drawMacroMenu(&ui_state);
    }

    redraw_needed = false;
    return true;
}

bool ui_pushEvent(const uint8_t type, const uint32_t data)
{
    uint8_t newHead = (evQueue_wrPos + 1) % MAX_NUM_EVENTS;

    // Queue is full
    if(newHead == evQueue_rdPos) return false;

    // Preserve atomicity when writing the new element into the queue.
    event_t event;
    event.type    = type;
    event.payload = data;

    evQueue[evQueue_wrPos] = event;
    evQueue_wrPos = newHead;

    return true;
}

void ui_terminate()
{
}
