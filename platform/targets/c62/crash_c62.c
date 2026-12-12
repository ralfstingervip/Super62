/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * C62 crash record in __noinit SRAM, AON hardware watchdog wrapper, and
 * integer-only printf linker wraps (SYS-01, SYS-14).
 */

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/fatal.h>
#include <zephyr/kernel.h>
#include "core/crc.h"
#include "interfaces/platform.h"

/* --------------------------------------------------------------------------
 * Integer-only printf linker wraps (SYS-14): forwards snprintf/vsnprintf/
 * sprintf to Newlib's integer-only vsniprintf/vsiprintf, saving ~13 KB flash.
 * -------------------------------------------------------------------------- */
extern int vsniprintf(char *buf, size_t size, const char *fmt, va_list ap);
extern int vsiprintf(char *buf, const char *fmt, va_list ap);

int __wrap_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
    return vsniprintf(buf, size, fmt, ap);
}

int __wrap_snprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int ret = vsniprintf(buf, size, fmt, ap);
    va_end(ap);
    return ret;
}

int __wrap_sprintf(char *buf, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int ret = vsiprintf(buf, fmt, ap);
    va_end(ap);
    return ret;
}

/* --------------------------------------------------------------------------
 * __noinit SRAM crash record (SYS-01)
 * -------------------------------------------------------------------------- */
#define CRASH_MAGIC 0xC620FA17u
#define BOOT_MAGIC  0xC620B007u

struct crashRecord {
    uint32_t magic;
    uint32_t reason;
    uint32_t pc;
    uint32_t lr;
    uint32_t uptimeMs;
    uint32_t bootCount;
    char thread[16];
    uint16_t crc;
};

static __noinit struct crashRecord crashRec;
static char lastCrashStr[80];
static bool hasLastCrash;

static uint16_t crashCrc(const struct crashRecord *rec)
{
    return crc_ccitt(rec, offsetof(struct crashRecord, crc));
}

void c62_crashInit(void)
{
    hasLastCrash = false;
    lastCrashStr[0] = '\0';

    if (crashRec.magic == CRASH_MAGIC && crashRec.crc == crashCrc(&crashRec)) {
        crashRec.thread[sizeof(crashRec.thread) - 1] = '\0';
        snprintf(lastCrashStr, sizeof(lastCrashStr),
                 "r=%lu pc=%08lx lr=%08lx up=%lu t=%s",
                 (unsigned long)crashRec.reason,
                 (unsigned long)crashRec.pc,
                 (unsigned long)crashRec.lr,
                 (unsigned long)crashRec.uptimeMs,
                 crashRec.thread[0] ? crashRec.thread : "?");
        hasLastCrash = true;
        crashRec.bootCount++;
        printk("Last crash: %s (boot #%lu)\n", lastCrashStr,
               (unsigned long)crashRec.bootCount);
    } else if (crashRec.magic == BOOT_MAGIC
               && crashRec.crc == crashCrc(&crashRec)) {
        crashRec.bootCount++;
    } else {
        memset(&crashRec, 0, sizeof(crashRec));
        crashRec.bootCount = 1u;
    }

    /* Clear crash magic so a subsequent clean reboot does not re-report it */
    crashRec.magic = BOOT_MAGIC;
    crashRec.crc = crashCrc(&crashRec);
}

bool platform_lastCrash(char *buf, size_t len)
{
    if (!hasLastCrash)
        return false;
    if (buf != NULL && len > 0u)
        snprintf(buf, len, "%s", lastCrashStr);
    return true;
}

void k_sys_fatal_error_handler(unsigned int reason, const z_arch_esf_t *esf)
{
    uint32_t prevBoots = (crashRec.magic == BOOT_MAGIC
                          || crashRec.magic == CRASH_MAGIC)
                             ? crashRec.bootCount
                             : 0u;

    memset(&crashRec, 0, sizeof(crashRec));
    crashRec.magic = CRASH_MAGIC;
    crashRec.reason = (uint32_t)reason;
    crashRec.pc = (esf != NULL) ? esf->basic.pc : 0u;
    crashRec.lr = (esf != NULL) ? esf->basic.lr : 0u;
    crashRec.uptimeMs = (uint32_t)k_uptime_get();
    crashRec.bootCount = prevBoots;

    const char *tname = NULL;
    k_tid_t cur = k_current_get();
    if (cur != NULL)
        tname = k_thread_name_get(cur);
    if (tname != NULL && tname[0] != '\0')
        snprintf(crashRec.thread, sizeof(crashRec.thread), "%s", tname);
    else
        snprintf(crashRec.thread, sizeof(crashRec.thread), "?");

    crashRec.crc = crashCrc(&crashRec);

    printk("FATAL r=%u pc=0x%08lx lr=0x%08lx up=%lu t=%s\n", reason,
           (unsigned long)crashRec.pc, (unsigned long)crashRec.lr,
           (unsigned long)crashRec.uptimeMs, crashRec.thread);

    NVIC_SystemReset();
    while (1)
        ;
}

/* --------------------------------------------------------------------------
 * AON Hardware Watchdog (SYS-01)
 * -------------------------------------------------------------------------- */
#define WDT_TIMEOUT_MS 8000u
#define WDT_GRACE_MS   4000u
#define WDT_HB_COUNT   2u

static const struct device *const wdtDev = DEVICE_DT_GET(DT_NODELABEL(wdt));
static bool wdtArmed;
static int wdtChannel = -1;
static int64_t wdtArmTime;
static volatile uint32_t hbCount[WDT_HB_COUNT];
static uint32_t hbLast[WDT_HB_COUNT];
static int64_t hbLastChange[WDT_HB_COUNT];

void c62_wdtDisable(void)
{
    wdtArmed = false;
    wdtChannel = -1;
    if (device_is_ready(wdtDev))
        wdt_disable(wdtDev);
}

void platform_wdtHeartbeat(unsigned id)
{
    if (id < WDT_HB_COUNT)
        __atomic_fetch_add(&hbCount[id], 1u, __ATOMIC_RELAXED);
}

void platform_wdtArm(void)
{
    if (!device_is_ready(wdtDev)) {
        printk("WDT device not ready\n");
        return;
    }

    struct wdt_timeout_cfg cfg = {
        .window = { .min = 0u, .max = WDT_TIMEOUT_MS },
        .callback = NULL,
        .flags = WDT_FLAG_RESET_SOC,
    };

    int ch = wdt_install_timeout(wdtDev, &cfg);
    if (ch < 0) {
        printk("WDT install_timeout failed: %d\n", ch);
        return;
    }

    int ret = wdt_setup(wdtDev, WDT_OPT_PAUSE_HALTED_BY_DBG);
    if (ret < 0) {
        printk("WDT setup failed: %d\n", ret);
        return;
    }

    int64_t now = k_uptime_get();
    wdtChannel = ch;
    wdtArmTime = now;
    for (unsigned i = 0; i < WDT_HB_COUNT; i++) {
        hbLast[i] = __atomic_load_n(&hbCount[i], __ATOMIC_RELAXED);
        hbLastChange[i] = now;
    }
    wdtArmed = true;
}

void platform_wdtFeed(void)
{
    if (!wdtArmed || wdtChannel < 0)
        return;

    int64_t now = k_uptime_get();
    bool alive = true;

    for (unsigned i = 0; i < WDT_HB_COUNT; i++) {
        uint32_t cur = __atomic_load_n(&hbCount[i], __ATOMIC_RELAXED);
        if (cur != hbLast[i]) {
            hbLast[i] = cur;
            hbLastChange[i] = now;
        } else if ((now - wdtArmTime) >= WDT_GRACE_MS
                   && (now - hbLastChange[i]) >= WDT_GRACE_MS) {
            alive = false;
        }
    }

    if (alive)
        wdt_feed(wdtDev, wdtChannel);
}
