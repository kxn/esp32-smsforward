#pragma once

/* Board identity embedded in every image (see board.c).
 *
 * A .smsfw update is only accepted by firmware that carries the exact same
 * layout/variant pair, so an ESP32-S3 update can never land on the ESP32-C3
 * board or the other way round.
 */

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

#if defined(CONFIG_IDF_TARGET_ESP32C3)
#define SMSF_BOARD_LAYOUT "dual-ml307a-c3-ab1"
#define SMSF_BOARD_VARIANT "4mb-no-psram"
#else
/* Host builds and the original target keep the S3 identity. */
#define SMSF_BOARD_LAYOUT "dual-ml307a-s3-ab1"
#define SMSF_BOARD_VARIANT "8mb-octal-psram"
#endif

#define SMSF_BOARD_DESC_MAGIC "SMSFBRD1"

typedef struct {
    char magic[8];
    char layout[32];
    char variant[32];
} smsf_board_desc_t;

extern const smsf_board_desc_t smsf_board_descriptor;
