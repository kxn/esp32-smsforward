#pragma once

/* Single place that decides where "big" dynamic buffers live.
 *
 * On the ESP32-S3 board the 8 MB octal PSRAM takes every large transient
 * buffer (MMS bodies, SMS assembly buffers, JSON documents, media payloads).
 * On the ESP32-C3 board there is no PSRAM, so the same code falls back to
 * internal RAM; callers already handle a NULL result, so an oversized
 * request degrades into a clean error instead of a crash.
 */

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

#ifdef CONFIG_SPIRAM
#define SMSF_BIG_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#else
#define SMSF_BIG_CAPS (MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL)
#endif

static inline void *smsf_big_alloc(size_t size)
{
    if (!size) return NULL;
    void *p = heap_caps_malloc(size, SMSF_BIG_CAPS);
    return p ? p : malloc(size);
}

static inline void *smsf_big_calloc(size_t count, size_t size)
{
    if (!count || !size) return NULL;
    if (size > (size_t)-1 / count) return NULL;
    size_t total = count * size;
    void *p = smsf_big_alloc(total);
    if (p) memset(p, 0, total);
    return p;
}

static inline void smsf_big_free(void *ptr)
{
    free(ptr);
}
