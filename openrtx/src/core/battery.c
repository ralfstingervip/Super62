/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/battery.h"
#include "hwconfig.h"
#include <stddef.h>

/*
 * Minimum and maximum battery voltages expressed in fixed point Q8.8 format.
 * Obtained by multiplying the values in volt by 256.
 */

#if defined(CONFIG_BAT_LIPO)
static const uint16_t vcell_max = 0x0414;   // 4.08V
static const uint16_t vcell_min = 0x039C;   // 3.61V
#elif defined (CONFIG_BAT_LIION)
/*
 * Piecewise-linear Li-ion OCV-to-SoC table (per-cell mV -> %).
 * For a 2S pack (CONFIG_BAT_NCELLS == 2): 6.40 V = 0%, 7.20 V = 10%,
 * 7.64 V = 50%, 8.30 V = 100%.
 */
static const struct {
    uint16_t mv;
    uint8_t pct;
} liion_lut[] = {
    { 3200,   0 },
    { 3450,   5 },
    { 3600,  10 },
    { 3680,  20 },
    { 3730,  30 },
    { 3770,  40 },
    { 3820,  50 },
    { 3870,  60 },
    { 3930,  70 },
    { 4000,  80 },
    { 4080,  90 },
    { 4150, 100 },
};
#elif defined(CONFIG_BAT_NONE)
#else
#error Please define a battery type into platform/targets/.../hwconfig.h
#endif

uint8_t battery_getCharge(uint16_t vbat)
{
    #if defined(CONFIG_BAT_NONE)
    /* Return full charge if no battery is present. */
    (void) vbat;
    return 100;
    #elif defined(CONFIG_BAT_LIION)
    const uint32_t vcell = (uint32_t)vbat / CONFIG_BAT_NCELLS;
    const size_t n = sizeof(liion_lut) / sizeof(liion_lut[0]);

    if (vcell <= liion_lut[0].mv)
        return 0;
    if (vcell >= liion_lut[n - 1].mv)
        return 100;

    for (size_t i = 1; i < n; i++) {
        if (vcell <= liion_lut[i].mv) {
            uint32_t dv = liion_lut[i].mv - liion_lut[i - 1].mv;
            uint32_t dp = liion_lut[i].pct - liion_lut[i - 1].pct;
            uint32_t num = (vcell - liion_lut[i - 1].mv) * dp + (dv / 2u);
            return (uint8_t)(liion_lut[i - 1].pct + num / dv);
        }
    }

    return 100;
    #else

    /*
     * Compute battery percentage by linear interpolation between zero and full
     * charge voltage values using Q8.8 fixed-point math to avoid using both
     * floating point and 64 bit variables, for maximum portability.
     *
     * Given that battery voltage parameter is an unsigned 16 bit value expressing
     * the voltage in mV, we first have to convert it to Q8.8 before computing
     * the charge percentage.
     *
     * Comparison between battery percentage computed using fixed point and
     * floating point routines on a voltage range from 10.83V to 12.45V with
     * increments of 1mV resulted in an average error of -0.015%, maximum error
     * of 0.79% and minimum error of -0.78%
     */

    const uint32_t vbat_max = vcell_max * CONFIG_BAT_NCELLS;
    const uint32_t vbat_min = vcell_min * CONFIG_BAT_NCELLS;

    uint32_t vb = vbat << 16;
    vb          = vb / 1000;
    vb          = (vb + 256) >> 8;

    /*
     * If the voltage is below minimum we return 0 to prevent an underflow in
     * the following calculation
     */
    if (vb < vbat_min) return 0;

    uint32_t diff   = vb - vbat_min;
    uint32_t range  = vbat_max - vbat_min;
    uint32_t result = ((diff << 8) / range) * 100;
    result         += 128;
    result         >>= 8;
    if(result > 100) result = 100;

    return result;

    #endif
}
