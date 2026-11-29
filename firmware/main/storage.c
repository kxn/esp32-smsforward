#include "storage.h"

#include <string.h>
#include "esp_log.h"
#include "esp_partition.h"
#include "sdkconfig.h"

#if CONFIG_SMSF_STORAGE_LITTLEFS
#include "esp_littlefs.h"
#else
#include "esp_vfs_fat.h"
#include "wear_levelling.h"
#endif

static const char *TAG = "storage";
static bool s_ready;

#if !CONFIG_SMSF_STORAGE_LITTLEFS
static wl_handle_t s_wl = WL_INVALID_HANDLE;
#endif

/* Both backends only format when the volume was never written to.  A volume that
 * holds unrecognised data is left untouched: the four stores are rewrite-safe
 * caches, but silently wiping them would lose the pending-delivery spool. */
static bool partition_is_erased(const esp_partition_t *p)
{
    /* 1 KiB chunks: this runs on the 6 KiB main task stack, and its result only
     * matters on the boot that has to decide whether a format is safe. */
    uint8_t buf[1024];
    for (size_t off = 0; off < p->size; off += sizeof(buf)) {
        size_t n = p->size - off;
        if (n > sizeof(buf)) n = sizeof(buf);
        if (esp_partition_read(p, off, buf, n) != ESP_OK) return false;
        for (size_t i = 0; i < n; i++) if (buf[i] != 0xFF) return false;
    }
    return true;
}

static esp_err_t mount_backend(const esp_partition_t *p, bool erased)
{
#if CONFIG_SMSF_STORAGE_LITTLEFS
    const esp_vfs_littlefs_conf_t cfg = {
        .base_path = STORAGE_MOUNT_POINT,
        .partition_label = STORAGE_PARTITION_LABEL,
        /* littlefs refuses to mount a volume it cannot read, so the only way to
         * recover a truncated first write is one format of a blank volume. */
        .format_if_mount_failed = erased,
        .read_only = false,
        .dont_mount = false,
    };
    esp_err_t e = esp_vfs_littlefs_register(&cfg);
    if (e != ESP_OK) return e;
    size_t total = 0, used = 0;
    if (esp_littlefs_info(STORAGE_PARTITION_LABEL, &total, &used) != ESP_OK) {
        esp_vfs_littlefs_unregister(STORAGE_PARTITION_LABEL);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "littlefs mounted at %s (%u of %u bytes used, initial format=%s)",
             STORAGE_MOUNT_POINT, (unsigned)used, (unsigned)total, erased ? "yes" : "no");
    return ESP_OK;
#else
    const esp_vfs_fat_mount_config_t cfg = {
        .format_if_mount_failed = erased,
        /* The stores open one file at a time, but every slot costs a 4 KiB
         * window, so keep the smallest number that still allows a rewrite
         * (spool .tmp next to the old file) without failing. */
        .max_files = 4,
        .allocation_unit_size = 4096,
    };
    esp_err_t e = esp_vfs_fat_spiflash_mount_rw_wl(STORAGE_MOUNT_POINT, STORAGE_PARTITION_LABEL, &cfg, &s_wl);
    if (e != ESP_OK) return e;
    ESP_LOGI(TAG, "FAT mounted at %s (initial format=%s)", STORAGE_MOUNT_POINT, erased ? "yes" : "no");
    return ESP_OK;
#endif
}

esp_err_t storage_mount(void)
{
    if (s_ready) return ESP_OK;
    const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
        ESP_PARTITION_SUBTYPE_DATA_FAT, "storage");
    if (!p) return ESP_ERR_NOT_FOUND;
#if CONFIG_SMSF_STORAGE_LITTLEFS
    /* Only a volume that was never written to may be formatted, but littlefs
     * lets the mount fail first, so the scan is skipped on every normal boot. */
    esp_err_t e = mount_backend(p, false);
    if (e != ESP_OK && partition_is_erased(p)) {
        ESP_LOGW(TAG, "volume was never written; formatting it now");
        e = mount_backend(p, true);
    }
#else
    bool erased = partition_is_erased(p);
    esp_err_t e = mount_backend(p, erased);
#endif
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "filesystem mount failed (%s); stores keep their RAM copies only",
                 esp_err_to_name(e));
        return e;
    }
    s_ready = true;
    return ESP_OK;
}

bool storage_ready(void) { return s_ready; }

esp_err_t storage_info(uint64_t *total_bytes, uint64_t *free_bytes)
{
    if (!s_ready) return ESP_ERR_INVALID_STATE;
#if CONFIG_SMSF_STORAGE_LITTLEFS
    size_t total = 0, used = 0;
    esp_err_t e = esp_littlefs_info(STORAGE_PARTITION_LABEL, &total, &used);
    if (e != ESP_OK) return e;
    if (total_bytes) *total_bytes = total;
    if (free_bytes) *free_bytes = (used <= total) ? (total - used) : 0;
    return ESP_OK;
#else
    return esp_vfs_fat_info(STORAGE_MOUNT_POINT, total_bytes, free_bytes);
#endif
}
