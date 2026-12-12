/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <zephyr/drivers/display.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/drivers/gpio.h>
#include <interfaces/display.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <hwconfig.h>
#include <string.h>
#include <math.h>

#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(display, LOG_LEVEL_DBG);

// ST7735R is a color display using RGB565 format (16 bits per pixel)
#define FB_SIZE (CONFIG_SCREEN_HEIGHT * CONFIG_SCREEN_WIDTH * 2)

static const struct device *displayDev;
static struct display_buffer_descriptor displayBufDesc = {
    .buf_size = FB_SIZE,
    .width = CONFIG_SCREEN_WIDTH,
    .height = CONFIG_SCREEN_HEIGHT,
    .pitch = CONFIG_SCREEN_WIDTH,
};

void display_init()
{
    LOG_INF("Display init");
    displayDev = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));

    if (!device_is_ready(displayDev)) {
        LOG_ERR("Display device not ready");
        return;
    }

    // Turn display on
    display_blanking_off(displayDev);
    LOG_INF("Display init done");
}

void display_terminate()
{
    if (displayDev != NULL) {
        display_blanking_on(displayDev);
    }
}

void display_renderRows(uint8_t startRow, uint8_t endRow, void *fb)
{
    if (startRow >= CONFIG_SCREEN_HEIGHT || endRow >= CONFIG_SCREEN_HEIGHT
        || startRow > endRow) {
        return;
    }

    uint8_t *frameBuffer = (uint8_t *)fb;
    uint16_t rowSize = CONFIG_SCREEN_WIDTH * 2; // 2 bytes per pixel
    uint16_t rowCount = endRow - startRow + 1;

    // Set up buffer descriptor for partial update
    struct display_buffer_descriptor bufDesc = {
        .buf_size = rowSize * rowCount,
        .width = CONFIG_SCREEN_WIDTH,
        .height = rowCount,
        .pitch = CONFIG_SCREEN_WIDTH,
    };

    // Calculate start position in buffer (already big-endian RGB565 on C62)
    size_t offset = startRow * rowSize;
    uint8_t *srcPtr = frameBuffer + offset;

    // Write directly from framebuffer (no shadow buffer copy)
    display_write(displayDev, 0, startRow, &bufDesc, srcPtr);
}

void display_render(void *fb)
{
    /* Framebuffer is already stored in big-endian RGB565 panel order */
    display_write(displayDev, 0, 0, &displayBufDesc, fb);
}

void display_setBacklightLevel(uint8_t level)
{
    if (level > 100)
        level = 100;

    // Calculate duty cycle (1000us period = 1kHz) on pin A02
    uint32_t period_us = 1000; // 1kHz PWM frequency
    uint32_t adjusted_brightness_percent = 0;

    if (level > 0) {
        // Apply non-linear mapping for better low-end brightness control
        adjusted_brightness_percent = roundf(level * level / 105.0f) + 5;
    }

    uint32_t pulse_us = (period_us * adjusted_brightness_percent) / 100;

    int ret = pwm_set_dt(&pwm_lcd_backlight, PWM_USEC(period_us),
                         PWM_USEC(pulse_us));

    if (ret < 0) {
        LOG_ERR("Failed to set display PWM: %d", ret);
    }

    // The keypad is lit with the screen, and dark when it sleeps
    gpio_pin_set_dt(&led_keyboard, level > 0 ? 1 : 0);
}
