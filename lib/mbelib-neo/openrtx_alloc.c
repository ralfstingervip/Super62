/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * OpenRTX: the allocator of mbelib-neo and PFFFT on the C62 (openrtx_alloc.h),
 * plus shared DTCM scratchpad, PSRAM stacks/FIFO, and one-time cache init
 * reused by mutually exclusive DMR/NXDN and P25 speech decoders.
 * They allocate their FFT plans once, on first use, and keep them: a pool
 * handed out in order is enough, and free() does nothing. The pool is in
 * PSRAM, not cleared at boot: calloc() clears what it hands out.
 */

#undef malloc
#undef calloc
#undef realloc
#undef free

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <mbelib-neo/mbelib.h>
#ifdef __ZEPHYR__
#include <zephyr/kernel.h>
#else
#include <pthread.h>
#endif

#ifndef MBE_OPENRTX_LARGE
#define MBE_OPENRTX_LARGE
#endif

#if defined(__ZEPHYR__)
#define MBE_OPENRTX_FAST __attribute__((section(".dtcm_bss")))
#else
#define MBE_OPENRTX_FAST
#endif

/* Shared DTCM vocoder scratchpad (8 kB; DMR/NXDN and P25 never run together) */
mbe_parms mbeDtcmCur MBE_OPENRTX_FAST;
mbe_parms mbeDtcmPrev MBE_OPENRTX_FAST;
mbe_parms mbeDtcmEnh MBE_OPENRTX_FAST;
float mbeDtcmAout[160] MBE_OPENRTX_FAST;

/* Shared PSRAM speech stacks and decoded PCM FIFO (12 x 160 samples) */
uint8_t mbeOpenrtxThreadStack[48 * 1024] MBE_OPENRTX_LARGE
    __attribute__((aligned(8)));
#ifdef __ZEPHYR__
Z_KERNEL_STACK_DEFINE_IN(mbeOpenrtxWriterStack, 2048, MBE_OPENRTX_LARGE);
const size_t mbeOpenrtxWriterStackSize =
    K_KERNEL_STACK_SIZEOF(mbeOpenrtxWriterStack);
#else
uint8_t mbeOpenrtxWriterStack[2048] MBE_OPENRTX_LARGE
    __attribute__((aligned(8)));
const size_t mbeOpenrtxWriterStackSize = sizeof(mbeOpenrtxWriterStack);
#endif
int16_t mbeOpenrtxPcmFifo[12 * 160] MBE_OPENRTX_LARGE;

#ifdef MBE_OPENRTX_LARGE
void mbe_openrtxReset(void);
void mbe_openrtxResetImbe(void);
#endif

/* In .bss (zeroed at boot): clear uninitialised PSRAM DCT caches once only,
 * avoiding races with concurrent TetraCallRec playback on later mode starts */
static bool openrtxCachesInited;
#ifdef __ZEPHYR__
static K_MUTEX_DEFINE(mbeOpenrtxDecodeMutex);
#else
static pthread_mutex_t mbeOpenrtxDecodeMutex = PTHREAD_MUTEX_INITIALIZER;
#endif

void mbe_openrtxLock(void)
{
#ifdef __ZEPHYR__
    k_mutex_lock(&mbeOpenrtxDecodeMutex, K_FOREVER);
#else
    pthread_mutex_lock(&mbeOpenrtxDecodeMutex);
#endif
}

void mbe_openrtxUnlock(void)
{
#ifdef __ZEPHYR__
    k_mutex_unlock(&mbeOpenrtxDecodeMutex);
#else
    pthread_mutex_unlock(&mbeOpenrtxDecodeMutex);
#endif
}

void mbe_openrtxInitOnce(void)
{
#ifdef __ZEPHYR__
    k_sched_lock();
#endif
    if (!openrtxCachesInited) {
#ifdef MBE_OPENRTX_LARGE
        mbe_openrtxReset();
        mbe_openrtxResetImbe();
#endif
        openrtxCachesInited = true;
    }
#ifdef __ZEPHYR__
    k_sched_unlock();
#endif
}

/* The decoder's plans take about 8 kB, the encoder's context about 38 kB */
#ifdef MBE_OPENRTX_ENCODER
#define POOL_BYTES (64 * 1024)
#else
#define POOL_BYTES (16 * 1024)
#endif
#define ALIGN 16

static uint8_t pool[POOL_BYTES] __attribute__((section(".psram_section"),
                                               aligned(ALIGN)));
static size_t used;

void *mbe_openrtx_malloc(size_t n)
{
    size_t size = (n + ALIGN - 1) & ~(size_t)(ALIGN - 1);
    void *p = NULL;
#ifdef __ZEPHYR__
    k_sched_lock();
#endif
    if (n != 0 && size <= POOL_BYTES - used) {
        p = &pool[used];
        used += size;
    }
#ifdef __ZEPHYR__
    k_sched_unlock();
#endif
    return p;
}

void *mbe_openrtx_calloc(size_t n, size_t size)
{
    if (size != 0 && n > (size_t)-1 / size)
        return NULL;
    void *p = mbe_openrtx_malloc(n * size);
    if (p != NULL)
        memset(p, 0, n * size);
    return p;
}

void *mbe_openrtx_realloc(void *p, size_t n)
{
    /* Not used by the decoder or encoder: a new block, the old one left */
    void *q = mbe_openrtx_malloc(n);
    if (q != NULL && p != NULL)
        memcpy(q, p, n);
    return q;
}

void mbe_openrtx_free(void *p)
{
    (void)p;
}
