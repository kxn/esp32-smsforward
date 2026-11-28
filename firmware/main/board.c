#include <stdint.h>

#include "board.h"
#include "esp_log.h"
#include "nvs.h"

_Static_assert(sizeof(SMSF_BOARD_LAYOUT) <= 32, "Update board/layout ID must be NUL terminated");
_Static_assert(sizeof(SMSF_BOARD_VARIANT) <= 32, "Update board variant must be NUL terminated");

/* ESP-IDF places this descriptor immediately after esp_app_desc in the image. */
const smsf_board_desc_t smsf_board_descriptor
    __attribute__((section(".rodata_custom_desc"))) = {
        .magic = SMSF_BOARD_DESC_MAGIC,
        .layout = SMSF_BOARD_LAYOUT,
        .variant = SMSF_BOARD_VARIANT,
    };

#define BOARD_PIN_PROBE_NAMESPACE "board"
/* Layout of the cached byte: bit0..1 TX/RX swapped, bit2..3 enable idle level,
 * bit4..5 per-modem validity. Stored absolute rather than as "inverted", so a
 * release that changes the board default cannot flip a cached entry. */
#define BOARD_PIN_PROBE_KEY "probe3"

bool board_pin_probe_load(board_pin_probe_t *probe)
{
    uint8_t stored = 0;
    nvs_handle_t h;
    probe->swap_mask = 0;
    probe->en_high_mask = 0;
    probe->valid_mask = 0;
    if (nvs_open(BOARD_PIN_PROBE_NAMESPACE, NVS_READONLY, &h) != ESP_OK) return false;
    esp_err_t err = nvs_get_u8(h, BOARD_PIN_PROBE_KEY, &stored);
    nvs_close(h);
    if (err != ESP_OK) return false;
    probe->swap_mask = (uint8_t)(stored & 0x03u);
    probe->en_high_mask = (uint8_t)((stored >> 2) & 0x03u);
    probe->valid_mask = (uint8_t)((stored >> 4) & 0x03u);
    return probe->valid_mask != 0;
}

void board_pin_probe_save(const board_pin_probe_t *probe)
{
    uint8_t value = (uint8_t)((probe->swap_mask & 0x03u) |
                              ((probe->en_high_mask & 0x03u) << 2) |
                              ((probe->valid_mask & 0x03u) << 4));
    nvs_handle_t h;
    if (nvs_open(BOARD_PIN_PROBE_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_u8(h, BOARD_PIN_PROBE_KEY, value) == ESP_OK) nvs_commit(h);
    nvs_close(h);
}
