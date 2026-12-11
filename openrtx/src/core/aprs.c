/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include "hwconfig.h"
#include "core/aprs.h"
#include "interfaces/delays.h"

#ifdef CONFIG_APRS

/* The heard list, raw frames and TX queue: in PSRAM on the C62 (not zeroed
 * at boot: only the entries counted below are read) */
#ifdef CONFIG_APRS_SECTION
#define APRS_MEMORY __attribute__((section(CONFIG_APRS_SECTION)))
#else
#define APRS_MEMORY
#endif

/* aprs_design.md: the default (Australia) first */
const aprs_preset_t aprs_presets[] = {
    { "Australia", 145175000 },   { "N. America", 144390000 },
    { "Europe", 144800000 },      { "New Zealand", 144575000 },
    { "China", 144640000 },       { "Japan", 144660000 },
    { "Brazil", 145570000 },      { "Argentina", 144930000 },
    { "Philippines", 144740000 }, { "ISS", 145825000 },
    { "UHF R1", 432500000 },
};
const uint8_t aprs_nPresets = sizeof(aprs_presets) / sizeof(aprs_presets[0]);

struct frame {
    uint16_t len;
    uint8_t data[AX25_MAX_FRAME];
};

/*
 * ponytail: one lock for everything; frames arrive a few a second at most
 */
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static uint32_t freqCache;
static bool requested;
static bool txActive;
static uint32_t generation;
static uint32_t session;

static aprs_station_t heard[APRS_HEARD_MAX] APRS_MEMORY;
static uint8_t nHeard;
static uint32_t rxTotal;

static struct frame raw[APRS_RAW_MAX] APRS_MEMORY;
static uint32_t rawSeq; /* Of the newest frame, 0 for none yet */

static struct frame txq[APRS_TXQ_MAX] APRS_MEMORY;
static uint8_t txHead, txCount;
static uint32_t txTotal;

/* Built by the rtx thread, outside the lock (always memset before use) */
static aprs_station_t work APRS_MEMORY;

void aprs_setFrequency(uint32_t freq)
{
    __atomic_store_n(&freqCache, freq, __ATOMIC_RELEASE);
}

uint32_t aprs_frequency(void)
{
    uint32_t hz = __atomic_load_n(&freqCache, __ATOMIC_ACQUIRE);
    return (hz != 0) ? hz : aprs_presets[0].freq;
}

bool aprs_txAllowed(uint32_t hz)
{
    return (hz >= 144000000U && hz <= 148000000U)
        || (hz >= 420000000U && hz <= 450000000U);
}

void aprs_start(void)
{
    pthread_mutex_lock(&mutex);
    rxTotal = 0;
    txHead = 0;
    txCount = 0;
    requested = true;
    session++;
    generation++;
    pthread_mutex_unlock(&mutex);
}

void aprs_stop(void)
{
    pthread_mutex_lock(&mutex);
    requested = false;
    txHead = 0;
    txCount = 0;
    session++;
    generation++;
    pthread_mutex_unlock(&mutex);
}

bool aprs_requested(void)
{
    pthread_mutex_lock(&mutex);
    bool req = requested;
    pthread_mutex_unlock(&mutex);
    return req;
}

uint32_t aprs_session(void)
{
    pthread_mutex_lock(&mutex);
    uint32_t s = session;
    pthread_mutex_unlock(&mutex);
    return s;
}

bool aprs_state(uint32_t *outSession)
{
    pthread_mutex_lock(&mutex);
    bool req = requested;
    if (outSession != NULL)
        *outSession = session;
    pthread_mutex_unlock(&mutex);
    return req;
}

void aprs_rxFrame(const uint8_t *frame, size_t len)
{
    ax25_frame_t f;
    bool ui = (len <= AX25_MAX_FRAME) && ax25_decode(frame, len, &f);

    if (ui) {
        memset(&work, 0, sizeof(work));
        memcpy(work.call, f.src, sizeof(work.call));
        work.call[sizeof(work.call) - 1] = '\0';
        aprs_parseFrame(&f, &work.info);
        ax25_toTnc2(&f, work.tnc2, sizeof(work.tnc2));
        work.lastHeard = (uint32_t)getTick();
        work.count = 1;
    }

    pthread_mutex_lock(&mutex);

    /* Every frame goes to the PC link, UI frame or not */
    if (len <= AX25_MAX_FRAME) {
        rawSeq++;
        struct frame *r = &raw[rawSeq % APRS_RAW_MAX];
        r->len = (uint16_t)len;
        memcpy(r->data, frame, len);
    }
    rxTotal++;

    if (ui) {
        /* Most recent first: the station moves (or comes in) at the top */
        uint8_t i = 0;
        while (i < nHeard && strcmp(heard[i].call, work.call) != 0)
            i++;
        if (i < nHeard)
            work.count = heard[i].count + 1;
        else if (nHeard < APRS_HEARD_MAX)
            nHeard++;
        else
            i = APRS_HEARD_MAX - 1; /* The oldest is dropped */
        memmove(&heard[1], &heard[0], i * sizeof(heard[0]));
        heard[0] = work;
    }

    generation++;
    pthread_mutex_unlock(&mutex);
}

uint8_t aprs_heardCount(void)
{
    pthread_mutex_lock(&mutex);
    uint8_t n = nHeard;
    pthread_mutex_unlock(&mutex);
    return n;
}

bool aprs_heardGet(uint8_t idx, aprs_station_t *out)
{
    pthread_mutex_lock(&mutex);
    bool ok = idx < nHeard;
    if (ok)
        *out = heard[idx];
    pthread_mutex_unlock(&mutex);
    return ok;
}

uint32_t aprs_rxTotal(void)
{
    pthread_mutex_lock(&mutex);
    uint32_t n = rxTotal;
    pthread_mutex_unlock(&mutex);
    return n;
}

uint32_t aprs_generation(void)
{
    pthread_mutex_lock(&mutex);
    uint32_t g = generation;
    pthread_mutex_unlock(&mutex);
    return g;
}

size_t aprs_rawNext(uint32_t *seq, uint8_t *buf, size_t bufSize)
{
    size_t len = 0;

    pthread_mutex_lock(&mutex);
    uint32_t oldest = (rawSeq > APRS_RAW_MAX) ? rawSeq - APRS_RAW_MAX + 1 : 1;
    uint32_t want = *seq + 1;
    /* Fell behind, or a number from before a restart: the oldest kept */
    if (want < oldest || *seq > rawSeq)
        want = oldest;
    if (want <= rawSeq) {
        const struct frame *r = &raw[want % APRS_RAW_MAX];
        len = (r->len < bufSize) ? r->len : bufSize;
        memcpy(buf, r->data, len);
        *seq = want;
    }
    pthread_mutex_unlock(&mutex);

    return len;
}

bool aprs_txQueue(const uint8_t *frame, size_t len)
{
    /* At least the two addresses and the control byte */
    if (frame == NULL || len < 15 || len > AX25_MAX_FRAME)
        return false;
    if (!aprs_txAllowed(aprs_frequency()))
        return false;

    pthread_mutex_lock(&mutex);
    bool ok = requested && txCount < APRS_TXQ_MAX;
    if (ok) {
        struct frame *t = &txq[(txHead + txCount) % APRS_TXQ_MAX];
        t->len = (uint16_t)len;
        memcpy(t->data, frame, len);
        txCount++;
        generation++;
    }
    pthread_mutex_unlock(&mutex);

    return ok;
}

static const char *const beaconMsgs[APRS_BEACON_MSG_COUNT] = {
    "Ultra 62 handheld",
    "QRV on 145.175 / FM",
    "Monitoring APRS",
    "Portable / SOTA",
    "Mobile",
    "Testing Ultra 62",
};

static const uint32_t beaconIntervalsMs[APRS_BEACON_INTERVAL_COUNT] = {
    0U,
    60000U,
    300000U,
    600000U,
    900000U,
};

static const char *const beaconIntervalNames[APRS_BEACON_INTERVAL_COUNT] = {
    "Off",
    "1 min",
    "5 min",
    "10 min",
    "15 min",
};

const char *aprs_beaconMsgName(uint8_t idx)
{
    if (idx >= APRS_BEACON_MSG_COUNT)
        idx = 0;
    return beaconMsgs[idx];
}

uint32_t aprs_beaconIntervalMs(uint8_t idx)
{
    if (idx >= APRS_BEACON_INTERVAL_COUNT)
        return 0U;
    return beaconIntervalsMs[idx];
}

const char *aprs_beaconIntervalName(uint8_t idx)
{
    if (idx >= APRS_BEACON_INTERVAL_COUNT)
        idx = 0;
    return beaconIntervalNames[idx];
}

static bool validBeaconCallsign(const char *s)
{
    if (s == NULL)
        return false;

    size_t len = strlen(s);
    while (len > 0 && s[len - 1] == ' ')
        len--;
    if (len == 0 || len > 6 || s[0] == ' ')
        return false;

    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
               || (c >= '0' && c <= '9');
        if (!ok)
            return false;
    }

    static const char def[] = "N0CALL";
    if (len == 6) {
        bool match = true;
        for (size_t i = 0; i < 6; i++) {
            char c = s[i];
            if (c >= 'a' && c <= 'z')
                c = (char)(c - 'a' + 'A');
            if (c != def[i]) {
                match = false;
                break;
            }
        }
        if (match)
            return false;
    }

    return true;
}

enum aprsTxResult aprs_sendBeacon(const char *callsign, uint8_t ssid,
                                  uint8_t msgIdx, int32_t latE4,
                                  int32_t lonE4)
{
    if (!aprs_requested())
        return APRS_TX_OFF;
    if (!validBeaconCallsign(callsign))
        return APRS_TX_BAD;
    if ((latE4 < -900000) || (latE4 > 900000)
        || (lonE4 < -1800000) || (lonE4 > 1800000))
        return APRS_TX_BAD;
    if (!aprs_txAllowed(aprs_frequency()))
        return APRS_TX_BAND;

    const char *msg = aprs_beaconMsgName(msgIdx);
    char info[96];
    if (latE4 != 0 || lonE4 != 0) {
        uint32_t absLat = (latE4 < 0) ? (uint32_t)(-latE4) : (uint32_t)latE4;
        uint32_t absLon = (lonE4 < 0) ? (uint32_t)(-lonE4) : (uint32_t)lonE4;
        uint32_t latD = absLat / 10000U;
        uint32_t latHmin = ((absLat % 10000U) * 6U + 5U) / 10U;
        uint32_t lonD = absLon / 10000U;
        uint32_t lonHmin = ((absLon % 10000U) * 6U + 5U) / 10U;
        snprintf(info, sizeof(info), "!%02u%02u.%02u%c/%03u%02u.%02u%c[%s",
                 (unsigned)latD, (unsigned)(latHmin / 100U),
                 (unsigned)(latHmin % 100U), (latE4 < 0) ? 'S' : 'N',
                 (unsigned)lonD, (unsigned)(lonHmin / 100U),
                 (unsigned)(lonHmin % 100U), (lonE4 < 0) ? 'W' : 'E', msg);
    } else {
        snprintf(info, sizeof(info), ">%s", msg);
    }

    uint8_t frame[AX25_MAX_FRAME];
    size_t len = ax25_encodeUi("APU062", 0, callsign, ssid, "WIDE1", 1, info,
                               frame, sizeof(frame));
    if (len == 0)
        return APRS_TX_BAD;

    if (!aprs_txQueue(frame, len))
        return aprs_requested() ? APRS_TX_FULL : APRS_TX_OFF;

    return APRS_TX_OK;
}

size_t aprs_txNext(uint8_t *buf, size_t bufSize)
{
    size_t len = 0;

    pthread_mutex_lock(&mutex);
    if (requested && txCount > 0) {
        const struct frame *t = &txq[txHead];
        if (buf != NULL && t->len <= bufSize) {
            len = t->len;
            memcpy(buf, t->data, len);
        }
        txHead = (txHead + 1) % APRS_TXQ_MAX;
        txCount--;
        generation++;
    }
    pthread_mutex_unlock(&mutex);

    return len;
}

uint32_t aprs_txTotal(void)
{
    pthread_mutex_lock(&mutex);
    uint32_t n = txTotal;
    pthread_mutex_unlock(&mutex);
    return n;
}

bool aprs_txActive(void)
{
    pthread_mutex_lock(&mutex);
    bool on = txActive;
    pthread_mutex_unlock(&mutex);
    return on;
}

void aprs_setTxActive(bool on)
{
    pthread_mutex_lock(&mutex);
    txActive = on;
    if (on)
        txTotal++; /* Counted when keyed: a frame can still be dropped */
    generation++;
    pthread_mutex_unlock(&mutex);
}

#endif /* CONFIG_APRS */

static uint16_t afLevel; /* Peak << 8 | RMS, percent */

void aprs_setAfLevel(uint8_t peak, uint8_t rms)
{
    __atomic_store_n(&afLevel, (uint16_t)((peak << 8) | rms),
                     __ATOMIC_RELEASE);
}

void aprs_getAfLevel(uint8_t *peak, uint8_t *rms)
{
    uint16_t level = __atomic_load_n(&afLevel, __ATOMIC_ACQUIRE);
    *peak = (uint8_t)(level >> 8);
    *rms = (uint8_t)level;
}
