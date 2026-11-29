#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* Mount point and partition label of the volume.  The backend (FAT on the PSRAM
 * board, littlefs on the PSRAM-less one) is selected by CONFIG_SMSF_STORAGE_*;
 * both are driven through plain POSIX stdio, so the stores do not care. */
#define STORAGE_MOUNT_POINT "/data"
#define STORAGE_PARTITION_LABEL "storage"

esp_err_t storage_mount(void);
bool storage_ready(void);
/* Total and free bytes of the mounted volume; either pointer may be NULL.
 * Returns an error when no volume is mounted. */
esp_err_t storage_info(uint64_t *total_bytes, uint64_t *free_bytes);
