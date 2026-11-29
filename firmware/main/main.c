#include "modem_timing.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"

#include "board.h"
#include "smsf_caps.h"
#include "modem.h"
#include "console.h"
#include "sms.h"
#include "sms_spool.h"
#include "cmd.h"
#include "feishu.h"
#include "cmd_policy.h"
#include "sim_number_policy.h"
#include "cfg.h"
#include "peer_mark.h"
#include "wifi.h"
#include "ble.h"
#include "lan_web.h"
#include "rpc.h"
#include "health.h"
#include "net_health.h"
#include "nvs_flash.h"
#include "device_status.h"
#include "storage.h"
#include "runtime.h"
#include "power_policy.h"
#include "factory_reset.h"
#include "firmware_update.h"
#include "ble_lifecycle_policy.h"

static const char *TAG = "app";

/* 鍚姩澶辫触璁℃暟锛氳蒋浠跺浣嶄笉娓呴浂锛岀敤浜庤嚜鍔ㄨ繘鍏ュ畨鍏ㄦā寮?*/
#define BOOT_MAGIC 0x5A5A5A5A
RTC_NOINIT_ATTR static uint32_t s_boot_magic;
RTC_NOINIT_ATTR static uint32_t s_boot_fail;

static modem_t s_modems[MODEM_COUNT];
static bool s_safe_mode;
static TaskHandle_t s_net_task;
device_slot_status_t device_slots[2];
static char s_slot_sim[MODEM_COUNT][32];
static SemaphoreHandle_t s_identity_lock[MODEM_COUNT];

esp_err_t cmd_refresh_slot_number(int i, char *number, size_t number_len)
{
    if (i < 0 || i >= MODEM_COUNT || !number || number_len == 0) return ESP_ERR_INVALID_ARG;
    if (!s_identity_lock[i] || xSemaphoreTake(s_identity_lock[i], pdMS_TO_TICKS(1000)) != pdTRUE)
        return MODEM_ERR_BUSY;
    number[0] = '\0';

    char resp[640] = {0}, candidate[32] = {0}, key[12];
    const char *source = NULL;
    esp_err_t e = modem_cmd(&s_modems[i], "AT+CNUM", resp, sizeof(resp), AT_SIM_IDENTITY_MS);
    if (e == ESP_OK && sim_number_parse_cnum(resp, candidate, sizeof(candidate)) &&
        cmd_policy_local_number(candidate, key, sizeof(key))) {
        source = "CNUM";
    } else {
        if (e != ESP_OK && e != ESP_FAIL) goto transport_error;
        memset(resp, 0, sizeof(resp));
        e = modem_cmd(&s_modems[i], "AT+CPBS=\"ON\"", resp, sizeof(resp), AT_SETUP_MS);
        if (e != ESP_OK && e != ESP_FAIL) goto transport_error;
        if (e == ESP_OK) {
            memset(resp, 0, sizeof(resp));
            e = modem_cmd(&s_modems[i], "AT+CPBR=1", resp, sizeof(resp), 5000);
            if (e != ESP_OK && e != ESP_FAIL) goto transport_error;
            if (e == ESP_OK && sim_number_parse_own_phonebook(resp, candidate, sizeof(candidate)) &&
                cmd_policy_local_number(candidate, key, sizeof(key))) {
                source = "ON";
            }
        }
    }

    if (!source) {
        uint8_t binary[255], count=0;
        uint16_t record_len=0;
        size_t binary_len=0;
        memset(resp,0,sizeof(resp));
        e=modem_cmd(&s_modems[i],"AT+CRSM=192,28480,0,0,0",resp,sizeof(resp),AT_SIM_IDENTITY_MS);
        if (e!=ESP_OK && e!=ESP_FAIL) goto transport_error;
        if (e==ESP_OK && sim_number_parse_crsm(resp,binary,sizeof(binary),&binary_len) &&
            sim_number_msisdn_layout(binary,binary_len,&record_len,&count)) {
            unsigned limit=count<2?count:2;
            for (unsigned record_no=1;record_no<=limit && !source;record_no++) {
                char command[48];
                snprintf(command,sizeof(command),"AT+CRSM=178,28480,%u,4,%u",record_no,record_len);
                memset(resp,0,sizeof(resp));
                e=modem_cmd(&s_modems[i],command,resp,sizeof(resp),AT_SIM_IDENTITY_MS);
                if (e!=ESP_OK && e!=ESP_FAIL) goto transport_error;
                if (e==ESP_OK && sim_number_parse_crsm(resp,binary,sizeof(binary),&binary_len) &&
                    binary_len==record_len &&
                    sim_number_decode_msisdn(binary,binary_len,candidate,sizeof(candidate)) &&
                    cmd_policy_local_number(candidate,key,sizeof(key))) source="EF_MSISDN";
            }
        }
    }

    if (source) {
        strlcpy(s_slot_sim[i],candidate,sizeof(s_slot_sim[i]));
        ESP_LOGI(TAG,"SIM %d number source: %s",i+1,source);
    } else s_slot_sim[i][0]='\0';

    const app_cfg_t *c = cfg_get();
    bool manual = cmd_policy_local_number(c->slot_num[i], key, sizeof(key));
    const char *resolved = s_slot_sim[i][0] ? s_slot_sim[i] :
        manual ? c->slot_num[i] : "未知";
    bool has_number = s_slot_sim[i][0] || manual;
    if (strlcpy(number, resolved, number_len) >= number_len) {
        xSemaphoreGive(s_identity_lock[i]); return ESP_ERR_INVALID_SIZE;
    }
    cmd_set_slot(i, NULL, resolved);
    if (!source && manual) ESP_LOGI(TAG,"SIM %d number source: manual",i+1);
    xSemaphoreGive(s_identity_lock[i]);
    return has_number ? ESP_OK : ESP_ERR_NOT_FOUND;
transport_error:
    s_slot_sim[i][0]='\0';
    cmd_set_slot(i,NULL,"未知");
    xSemaphoreGive(s_identity_lock[i]);
    return e;
}

static void resolve_slot_number(int i)
{
    char number[32];
    esp_err_t e = cmd_refresh_slot_number(i, number, sizeof(number));
    if (e != ESP_OK) ESP_LOGW(TAG, "SIM %d phone number unavailable (%d)", i + 1, (int)e);
}

void device_slot_config_changed(int slot, const char *name, const char *number)
{
    if (slot < 0 || slot >= MODEM_COUNT) return;
    char key[12];
    const char *resolved = s_slot_sim[slot][0] ? s_slot_sim[slot] :
                           (number && cmd_policy_local_number(number, key, sizeof(key))) ? number :
                           "未知";
    cmd_set_slot(slot, name, resolved);
}

void network_config_changed(void)
{
    if (s_net_task) xTaskNotifyGive(s_net_task);
}

bool device_local_recovery_mode(void)
{
    return s_safe_mode;
}

static int response_int(const char *s, const char *key)
{
    const char *p = strstr(s, key); if (!p) return -1;
    p += strlen(key); while (*p && (*p < '0' || *p > '9')) p++;
    return *p ? atoi(p) : -1;
}

static void slot_status_task(void *arg)
{
    (void)arg;
    bool was_registered[MODEM_COUNT] = {0};
    uint8_t identity_attempts[MODEM_COUNT] = {0};
    int64_t identity_retry_at[MODEM_COUNT] = {0};
    vTaskDelay(pdMS_TO_TICKS(20000));
    while (1) {
        for (int i = 0; i < MODEM_COUNT; i++) {
            char r[256] = {0};
            if (modem_cmd(&s_modems[i], "AT+CEREG?", r, sizeof(r), AT_REGISTRATION_MS) == ESP_OK) {
                int stat = cmd_policy_cereg_stat(r);
                device_slots[i].registered = stat == 1 || stat == 5;
                int64_t now = esp_timer_get_time() / 1000;
                if (device_slots[i].registered && !was_registered[i]) {
                    identity_attempts[i] = 0;
                    identity_retry_at[i] = now + 5000;
                }
                device_slots[i].operator_name[0] = 0;
                device_slots[i].csq = -1;
                memset(r, 0, sizeof(r));
                if (modem_cmd(&s_modems[i], "AT+COPS?", r, sizeof(r), AT_OPERATOR_MS) == ESP_OK)
                    sim_number_response_field(r, "+COPS:", 2, device_slots[i].operator_name,
                                              sizeof(device_slots[i].operator_name));
                memset(r, 0, sizeof(r));
                if (modem_cmd(&s_modems[i], "AT+CSQ", r, sizeof(r), AT_SIGNAL_MS) == ESP_OK) {
                    int q = response_int(r, "+CSQ:");
                    device_slots[i].csq = q >= 0 && q <= 31 ? q : -1;
                }
                device_slots[i].valid = true;
                if (device_slots[i].registered && identity_attempts[i] < 3 &&
                    now >= identity_retry_at[i]) {
                    char number[32];
                    esp_err_t identity = cmd_refresh_slot_number(i, number, sizeof(number));
                    static const uint32_t delays[] = {15000, 60000, 180000};
                    identity_retry_at[i] = now + delays[identity_attempts[i]++];
                    if (identity == ESP_OK && s_slot_sim[i][0]) identity_attempts[i] = 3;
                }
                was_registered[i] = device_slots[i].registered;
            } else device_slots[i].valid = false;
        }
        /* Keep dashboard status useful without polling both modems too often. */
        vTaskDelay(pdMS_TO_TICKS(30000));
    }
}

static void boot_ok_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(60000));
    s_boot_fail = 0;
    ESP_LOGI(TAG, "boot healthy, failure counter cleared");
    vTaskDelete(NULL);
}

static void leds_init(void)
{
    uint64_t mask = 0;
#if BOARD_HAS_LED1
    mask |= 1ULL << PIN_LED1;
#endif
#if BOARD_HAS_LED2
    mask |= 1ULL << PIN_LED2;
#endif
    if (!mask) return;  /* carrier board without status LEDs (ESP32-C3 board) */
    gpio_config_t io = {
        .pin_bit_mask = mask,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
    board_led_set(PIN_LED1, 0);
    board_led_set(PIN_LED2, 0);
}

/* Board bring-up.
 *
 * The boot path is deliberately linear: one power cycle, the cached (or
 * documented) UART direction and enable level, then a generous wait for the
 * first AT answer. Brute-forcing all four combinations at boot cost up to a
 * minute per module and (worse) kept the SMS service from starting at all when
 * one module was slow. Alternative combinations are only tried from the health
 * monitor, which runs long after boot and only when a module stays silent
 * across hardware resets. */
#define MODEM_AT_BOOT_WAIT_MS 3000
#define MODEM_BOOT_SETTLE_MS 9000
#define MODEM_AT_PROBE_TRIES 2
/* A module that a previous boot left powered answers within a second or two. */
#define MODEM_RUNNING_PROBE_MS 1200
#define MODEM_RUNNING_SETTLE_MS 2000
/* An ML307 needs several seconds between power-on and the first AT answer, and
 * how long depends on the SIM and the network scan. Power-cycling it again only
 * restarts that wait, so poll one pin pair for a long window instead. */
#define MODEM_FIRST_ANSWER_WINDOW_MS 30000
#define MODEM_AT_PROBE_WINDOW_MS 12000
#define MODEM_AT_PROBE_POLL_MS 500
/* Cold SIM stack readiness after the module answered its first AT. */
#define MODEM_SIM_READY_WINDOW_MS 10000
#define MODEM_SIM_READY_POLL_MS 2000

static bool modem_at_reachable(modem_t *m)
{
    uart_flush_input(m->uart);
    for (int attempt = 0; attempt < MODEM_AT_PROBE_TRIES; attempt++) {
        if (modem_cmd(m, "AT", NULL, 0, AT_SETUP_MS) == ESP_OK) return true;
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    return false;
}

/* Power-cycle the module once on the given map and wait up to window_ms for the
 * first AT answer. */
static bool modem_try_pin_map(modem_t *m, const modem_pin_t *base, bool swap, bool en_high,
                              int window_ms)
{
    int tx = swap ? base->rx : base->tx;
    int rx = swap ? base->tx : base->rx;
    int idle = en_high ? 1 : 0;
    modem_set_pins(m, tx, rx);
    gpio_set_level(m->pin.rst, idle);
    modem_power_cycle(m, idle);
    vTaskDelay(pdMS_TO_TICKS(MODEM_AT_BOOT_WAIT_MS));
    int64_t deadline = esp_timer_get_time() + (int64_t)window_ms * 1000;
    while (!modem_at_reachable(m)) {
        if (esp_timer_get_time() >= deadline) return false;
        vTaskDelay(pdMS_TO_TICKS(MODEM_AT_PROBE_POLL_MS));
    }
    ESP_LOGW(TAG, "%s responds with TX=%d RX=%d EN idle level=%d%s", modem_name(m),
             tx, rx, idle, swap ? " (TX/RX swapped)" : "");
    return true;
}

static void modem_cache_pin_map(int idx, bool swap, bool en_high)
{
    board_pin_probe_t probe;
    if (!board_pin_probe_load(&probe)) probe = (board_pin_probe_t){0};
    uint8_t bit = (uint8_t)(1u << idx);
    bool same = ((probe.valid_mask & bit) != 0) && (((probe.swap_mask >> idx) & 1u) != 0) == swap &&
                (((probe.en_high_mask >> idx) & 1u) != 0) == en_high;
    if (same) return;
    probe.swap_mask = (uint8_t)(swap ? (probe.swap_mask | bit) : (probe.swap_mask & ~bit));
    probe.en_high_mask = (uint8_t)(en_high ? (probe.en_high_mask | bit) : (probe.en_high_mask & ~bit));
    probe.valid_mask = (uint8_t)(probe.valid_mask | bit);
    board_pin_probe_save(&probe);
}

/* Bring one module up on the cached map (or the board header's documented map on
 * a factory-fresh unit) and settle it. */
static bool modem_bring_up(int idx)
{
    modem_t *m = &s_modems[idx];
    const modem_pin_t *base = &MODEM_PINS[idx];
    board_pin_probe_t probe;
    if (!board_pin_probe_load(&probe)) probe = (board_pin_probe_t){0};
    uint8_t bit = (uint8_t)(1u << idx);
    bool cached = (probe.valid_mask & bit) != 0;
    bool swap = cached && (((probe.swap_mask >> idx) & 1u) != 0);
    bool en_high = cached ? (((probe.en_high_mask >> idx) & 1u) != 0)
                          : (SMSF_MODEM_EN_IDLE_LEVEL != 0);
    bool documented_high = SMSF_MODEM_EN_IDLE_LEVEL != 0;
    /* A restarted MCU leaves the module powered and its SIM stack up. Probing it
     * where it stands keeps the restart fast and avoids re-initialising the SIM
     * (which costs tens of seconds and can report "SIM not ready" meanwhile). */
    if (m->pin.tx == (swap ? base->rx : base->tx) && m->pin.rx == (swap ? base->tx : base->rx)) {
        gpio_set_level(m->pin.rst, en_high);
        vTaskDelay(pdMS_TO_TICKS(MODEM_RUNNING_PROBE_MS));
        if (modem_at_reachable(m)) {
            /* The module answers, but its SIM interface can be wedged from an
             * earlier unclean reset; only a real power cycle clears that. Check
             * the card before deciding to keep the module powered. */
            char card[64] = {0};
            bool sim_ready = modem_cmd(m, "AT+CPIN?", card, sizeof(card), AT_SIM_IDENTITY_MS) == ESP_OK &&
                             strstr(card, "READY");
            if (sim_ready) {
                ESP_LOGI(TAG, "%s already answering, keeping it powered", modem_name(m));
                modem_cache_pin_map(idx, swap, en_high);
                vTaskDelay(pdMS_TO_TICKS(MODEM_RUNNING_SETTLE_MS));
                return true;
            }
            ESP_LOGW(TAG, "%s answers but its SIM is not ready; power-cycling it", modem_name(m));
        }
    }
    if (modem_try_pin_map(m, base, swap, en_high, MODEM_FIRST_ANSWER_WINDOW_MS)) {
        modem_cache_pin_map(idx, swap, en_high);
    } else if ((swap || en_high != documented_high) &&
               modem_try_pin_map(m, base, false, documented_high, MODEM_AT_PROBE_WINDOW_MS)) {
        /* A cached entry can be wrong: a module that was merely slow to answer
         * when it was probed leaves a false result behind. Fall back to the
         * documented map and overwrite the cache. */
        ESP_LOGW(TAG, "%s: cached pin map did not answer, back on the documented map",
                 modem_name(m));
        modem_cache_pin_map(idx, false, documented_high);
    } else {
        return false;
    }
    /* Let the module finish booting its SIM stack before identity probing. */
    vTaskDelay(pdMS_TO_TICKS(MODEM_BOOT_SETTLE_MS));
    return true;
}

/* Last resort used by the health monitor: try the remaining UART direction and
 * enable-level combinations, shortest wait first, and cache whatever answers. */
static bool modem_reprobe_map(int idx)
{
    if (idx < 0 || idx >= MODEM_COUNT) return false;
    modem_t *m = &s_modems[idx];
    const modem_pin_t *base = &MODEM_PINS[idx];
    board_pin_probe_t probe;
    if (!board_pin_probe_load(&probe)) probe = (board_pin_probe_t){0};
    uint8_t bit = (uint8_t)(1u << idx);
    bool cached = (probe.valid_mask & bit) != 0;
    bool swap_stored = cached && (((probe.swap_mask >> idx) & 1u) != 0);
    bool high_stored = cached ? (((probe.en_high_mask >> idx) & 1u) != 0)
                              : (SMSF_MODEM_EN_IDLE_LEVEL != 0);
    const bool combos[4][2] = {
        { swap_stored, high_stored },
        { swap_stored, !high_stored },
        { !swap_stored, high_stored },
        { !swap_stored, !high_stored },
    };
    for (int c = 0; c < 4; c++) {
        if (!modem_try_pin_map(m, base, combos[c][0], combos[c][1], MODEM_AT_PROBE_WINDOW_MS))
            continue;
        modem_cache_pin_map(idx, combos[c][0], combos[c][1]);
        vTaskDelay(pdMS_TO_TICKS(MODEM_BOOT_SETTLE_MS));
        resolve_slot_number(idx);
        return true;
    }
    return false;
}

/* On a board without PSRAM a full TLS handshake needs about 30 KiB of transient
 * heap and bringing the two modems up peaks at about 23 KiB. Both fit into the
 * roughly 60 KiB that is free before either starts, but not at the same time, so
 * the modem bring-up waits for the websocket to be up (or for this deadline). */
static volatile bool s_feishu_online;
#if SMSF_LAN_MIN_FREE_HEAP > 0
#define MODEM_WAIT_FOR_LINK_MS 25000
#else
/* The PSRAM board has room for both peaks at once, and an outage must not delay
 * SMS reception behind a link that is not going to come up. */
#define MODEM_WAIT_FOR_LINK_MS 0
#endif

static void modems_boot_task(void *arg)
{
    (void)arg;
    if (s_safe_mode) {
        vTaskDelete(NULL);
        return;
    }
    /* Give the Feishu handshake the heap first: it is the largest transient
     * allocation in the firmware, and the AT pin probing below is the second. */
    {
        const int64_t deadline = esp_timer_get_time() + (int64_t)MODEM_WAIT_FOR_LINK_MS * 1000;
        while (!s_feishu_online && esp_timer_get_time() < deadline) {
            vTaskDelay(pdMS_TO_TICKS(250));
        }
    }
    /* Power-cycle both modules and probe the documented pin map; without a
     * reset here the SIM stack may stall on a warm start. */
    for (int i = 0; i < MODEM_COUNT; i++) {
        if (!modem_bring_up(i)) {
            ESP_LOGW(TAG, "%s startup handshake unavailable; background recovery will retry",
                     modem_name(&s_modems[i]));
            continue;
        }
        char resp[256] = {0};
        /* The SIM stack becomes ready well after the first AT answer, and how
         * long depends on the card and the network scan; poll instead of
         * sampling once and failing the whole boot. A stale window costs boot
         * time for every restart, so keep it short: slot_status_task and the
         * health monitor redo the SIM work once the card is up. */
        int64_t sim_deadline = esp_timer_get_time() + (int64_t)MODEM_SIM_READY_WINDOW_MS * 1000;
        for (;;) {
            memset(resp, 0, sizeof(resp));
            modem_cmd(&s_modems[i], "AT+CPIN?", resp, sizeof(resp), AT_SIM_IDENTITY_MS);
            ESP_LOGI(TAG, "%s CPIN: %s", modem_name(&s_modems[i]), resp);
            if (strstr(resp, "READY") || esp_timer_get_time() >= sim_deadline) break;
            vTaskDelay(pdMS_TO_TICKS(MODEM_SIM_READY_POLL_MS));
        }
        memset(resp, 0, sizeof(resp));
        modem_cmd(&s_modems[i], "AT+CEREG?", resp, sizeof(resp), AT_REGISTRATION_MS);
        ESP_LOGI(TAG, "%s CEREG: %s", modem_name(&s_modems[i]), resp);

        resolve_slot_number(i);
    }

    /* Start the monitors only now: they talk to the same UARTs, and a probe in
     * flight would be desynced by a health AT transaction. */
    health_set_reprobe(modem_reprobe_map);
    health_start(s_modems);
    net_health_start();

    /* The SMS workers are the last big allocation on this board and they land
     * right after two modem bring-ups and a TLS handshake, so give the heap a
     * few seconds to settle instead of disabling SMS for the whole session. */
    esp_err_t sms_err = ESP_FAIL;
    for (int attempt = 0; attempt < 10; attempt++) {
        sms_err = sms_init(s_modems);
        if (sms_err == ESP_OK) break;
        if (sms_err != ESP_ERR_NO_MEM) break;
        ESP_LOGW(TAG, "SMS service waiting for heap: %s, %u B free",
                 esp_err_to_name(sms_err), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
    if (sms_err != ESP_OK) {
        ESP_LOGE(TAG, "SMS service init failed: %s; boot not marked healthy", esp_err_to_name(sms_err));
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "modems ready");
    if (!s_safe_mode) xTaskCreate(boot_ok_task, "boot_ok", 2048, NULL, 3, NULL);
    /* The receive loop inherits this stack. Wi-Fi, TLS and BLE can all be
     * starting here; allocating a second 24 KiB stack can starve SMS/calls. */
    sms_run();
}

static void net_task(void *arg)
{
    (void)arg;
    int64_t fs_retry_at = 0;
    bool ntp_started = false;
    bool was_online = false;
    bool had_ip = false;
    bool lan_started = false;
    int64_t wifi_start_retry_at = 0;
    int64_t lan_start_retry_at = 0;
    uint32_t wifi_start_retry_ms = 1000;
    uint32_t lan_start_retry_ms = 1000;
    /* The management server costs about 9 KiB of heap; let the Feishu handshake
     * have that memory first and only expose the web UI once the link is up (or
     * when it is clearly not going to come up and the UI is the only way in). */
#if SMSF_LAN_MIN_FREE_HEAP > 0
    const int64_t lan_deadline_us = esp_timer_get_time() + 60000000;
#else
    /* The PSRAM board can serve the page while the link is still coming up. */
    const int64_t lan_deadline_us = 0;
#endif
    while (1) {
        const app_cfg_t *cfg = cfg_get();
        int64_t now = esp_timer_get_time() / 1000;
        bool has_ip = wifi_connected();
        if (had_ip && !has_ip) {
            lan_web_stop();
            feishu_ws_stop();
            lan_started = false;
            lan_start_retry_at = 0;
            lan_start_retry_ms = 1000;
        }
        if (had_ip != has_ip) fs_retry_at = 0;
        had_ip = has_ip;
        if (cfg->wifi_ssid[0] && !wifi_config_applied() && now >= wifi_start_retry_at) {
            esp_err_t e = wifi_start(cfg);
            if (e == ESP_OK) {
                wifi_start_retry_ms = 1000;
            } else {
                wifi_start_retry_at = now + wifi_start_retry_ms;
                wifi_start_retry_ms = wifi_start_retry_ms < 15000
                    ? wifi_start_retry_ms * 2 : 30000;
            }
        }
        const bool online = has_ip && time_synced() && feishu_online();
        const bool lan_allowed = (online || !feishu_configured() ||
                                  esp_timer_get_time() >= lan_deadline_us);
        if (has_ip && lan_allowed && !lan_started && now >= lan_start_retry_at) {
            esp_err_t web_err = lan_web_start();
            if (web_err == ESP_OK) {
                lan_started = true;
                lan_start_retry_ms = 1000;
            } else {
                ESP_LOGW(TAG, "LAN management server start deferred (%s)", esp_err_to_name(web_err));
                lan_start_retry_at = now + lan_start_retry_ms;
                lan_start_retry_ms = lan_start_retry_ms < 15000 ? lan_start_retry_ms * 2 : 30000;
            }
        }
        if (has_ip && !ntp_started) { sntp_start(); ntp_started = true; }
#if SMSF_FEISHU_WS
        if (has_ip && time_synced() && feishu_configured() &&
            !feishu_ws_connected() && now >= fs_retry_at) {
            esp_err_t e = feishu_ws_start();
            fs_retry_at = now + (e == ESP_OK ? 5000 : 8000);
        }
#else
        /* Without the websocket the bot's chat is polled; the interval is the
         * command latency on this board. */
        if (has_ip && time_synced() && feishu_configured() && now >= fs_retry_at) {
            esp_err_t e = feishu_poll_kick();
            fs_retry_at = now + (e == ESP_OK ? SMSF_FEISHU_POLL_MS : 30000);
        }
#endif
#if SMSF_FEISHU_WS
        const bool setup_done = cfg_setup_done();
        if (ble_lifecycle_can_complete(setup_done, has_ip, feishu_ws_connected()) &&
            rpc_complete_setup()) {
            ESP_LOGI(TAG, "Wi-Fi and authenticated Feishu websocket are online; closing BLE setup");
            ble_lockdown();
        }
#endif
        if (online && !was_online) {
            sms_retry_pending();
            sms_spool_notify();
        }
        was_online = online;
        s_feishu_online = online;
        if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000))) {
            fs_retry_at = 0;
            wifi_start_retry_at = 0;
            wifi_start_retry_ms = 1000;
            lan_start_retry_at = 0;
            lan_start_retry_ms = 1000;
        }
    }
}

static void on_peer_learned(const char *open_id, const char *chat_id)
{
    app_cfg_t *c = cfg_mut();
    if (open_id) strlcpy(c->open_id, open_id, sizeof(c->open_id));
    if (chat_id) strlcpy(c->chat_id, chat_id, sizeof(c->chat_id));
    cfg_save();
    ESP_LOGI(TAG, "peer persisted");
}

/* Everything that makes the device forward messages: modem workers, the Wi-Fi
 * supervisor, health probes. Kept in one place because a low-RAM board starts it
 * later than the console (see SMSF_DEFER_WORKERS_UNTIL_SETUP). */
static void workers_start(void)
{
    feishu_set_cmd_cb(cmd_handle);
    feishu_set_peer_cb(on_peer_learned);
    wifi_preinit(); /* Initialize the driver only; net_task owns the first start. */
    xTaskCreate(modems_boot_task, "modem_sms", SMSF_MODEM_TASK_STACK, NULL, 6, NULL);
    xTaskCreate(slot_status_task, "slot_status", SMSF_SLOT_STATUS_TASK_STACK, NULL, 3, NULL);
    xTaskCreate(net_task, "net", SMSF_NET_TASK_STACK, NULL, 4, &s_net_task);
    ESP_LOGI(TAG, "forwarding workers started");
}

#if SMSF_DEFER_WORKERS_UNTIL_SETUP
/* Without PSRAM the provisioning radio and the forwarding stack cannot share the
 * internal RAM: BLE alone wants about a third of the free heap. So the two modes
 * take turns on the same heap instead of one boot per mode: once the credentials
 * are stored and read back, the BLE stack is released and the forwarding workers
 * start in place. Nothing is applied that was not verified first, and if the heap
 * does not come back after the shutdown the supervisor reboots as it used to.
 * The PSRAM board keeps the original flow, where the app waits for a verified
 * Wi-Fi plus Feishu session before the setup is committed. */
#define SETUP_GRACE_MS 8000
#define SETUP_HANDOVER_WAIT_MS 10000
#define SETUP_LINK_WAIT_MS 45000

static bool setup_saved_matches(const app_cfg_t *cfg)
{
    app_cfg_t saved;
    if (!cfg || !cfg_setup_done() || cfg_read_setup_credentials(&saved) != ESP_OK) return false;
    return saved.wifi_ssid[0] && saved.app_id[0] && saved.app_secret[0] &&
           strcmp(saved.wifi_ssid, cfg->wifi_ssid) == 0 &&
           strcmp(saved.app_id, cfg->app_id) == 0 &&
           strcmp(saved.app_secret, cfg->app_secret) == 0;
}

/* Releasing Bluetooth is one-way until the next boot, so the credentials have to
 * prove themselves first: a mistyped password would otherwise leave a device that
 * is "provisioned" with no address and no way back in over the air. */
static bool setup_link_ready(void)
{
    ESP_LOGI(TAG, "waiting up to %d ms for an IP with the stored credentials",
             SETUP_LINK_WAIT_MS);
    int64_t deadline = esp_timer_get_time() + (int64_t)SETUP_LINK_WAIT_MS * 1000;
    while (esp_timer_get_time() < deadline) {
        if (wifi_connected()) return true;
        vTaskDelay(pdMS_TO_TICKS(250));
    }
    return false;
}

static bool setup_hand_over(void)
{
    ESP_LOGI(TAG, "releasing Bluetooth to make room for the forwarding stack");
    ble_lockdown();
    int64_t deadline = esp_timer_get_time() + (int64_t)SETUP_HANDOVER_WAIT_MS * 1000;
    while (ble_active() && esp_timer_get_time() < deadline) vTaskDelay(pdMS_TO_TICKS(100));
    size_t free_int = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    if (ble_active() || free_int < (size_t)SMSF_HANDOVER_MIN_FREE ||
        largest < (size_t)SMSF_HANDOVER_MIN_BLOCK) {
        ESP_LOGW(TAG, "no room after the BLE shutdown: %u B free, %u B contiguous%s",
                 (unsigned)free_int, (unsigned)largest,
                 ble_active() ? ", stack still running" : "");
        return false;
    }
    ESP_LOGI(TAG, "handing over without a reboot: %u B free, %u B contiguous",
             (unsigned)free_int, (unsigned)largest);
    workers_start();
    return true;
}

static void setup_restart(void)
{
    uint32_t wait_ms = 500;
    for (;;) {
        if (!firmware_restart_reserve()) {
            /* Only the firmware update path holds the restart slot; saying so is
             * better than looping silently behind a Bluetooth link that is gone. */
            ESP_LOGW(TAG, "restart deferred: firmware update in progress, retrying in %u ms",
                     (unsigned)wait_ms);
            vTaskDelay(pdMS_TO_TICKS(wait_ms));
            wait_ms = wait_ms < 8000 ? wait_ms * 2 : 8000;
            continue;
        }
        sms_spool_persist();
        vTaskDelay(pdMS_TO_TICKS(200));
        esp_restart();
    }
}

static void setup_wait_task(void *arg)
{
    (void)arg;
    for (;;) {
        if (cfg_setup_done()) {
            /* Either the supervisor is late because something else committed the
             * setup, or the console did. Take the same handover path so BLE is
             * released first. */
            ESP_LOGI(TAG, "setup stored, entering forwarding mode");
            if (!setup_link_ready()) {
                ESP_LOGE(TAG, "stored credentials did not give an IP; keeping Bluetooth up");
                (void)cfg_clear_setup();
                vTaskDelay(pdMS_TO_TICKS(2000));
                continue;
            }
            if (setup_hand_over()) break;
            setup_restart();
        }
        const app_cfg_t *cfg = cfg_get();
        /* Only a submission counts: the stored credentials can already be
         * complete (a re-provision, or a console-only edit) without the user
         * having asked this boot to start forwarding. */
        if (cfg_setup_requested() && cfg->wifi_ssid[0] && cfg->app_id[0] &&
            cfg->app_secret[0] && cfg_commit_setup(cfg) == ESP_OK) {
            cfg_clear_setup_request();
            if (!setup_saved_matches(cfg)) {
                /* A write that does not read back must not cost the user the
                 * provisioning transport: stay in provisioning mode and retry. */
                ESP_LOGE(TAG, "stored setup does not read back; staying in provisioning mode");
                vTaskDelay(pdMS_TO_TICKS(5000));
                continue;
            }
            if (!setup_link_ready()) {
                ESP_LOGE(TAG, "stored credentials did not give an IP; keeping Bluetooth up");
                (void)cfg_clear_setup();
                vTaskDelay(pdMS_TO_TICKS(2000));
                continue;
            }
            ESP_LOGI(TAG, "setup saved and verified, forwarding mode in %d ms", SETUP_GRACE_MS);
            int64_t deadline = esp_timer_get_time() + (int64_t)SETUP_GRACE_MS * 1000;
            while (ble_connected() && esp_timer_get_time() < deadline)
                vTaskDelay(pdMS_TO_TICKS(200));
            if (setup_hand_over()) break;
            setup_restart();
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    vTaskDelete(NULL);
}
#endif

void app_main(void)
{
    firmware_boot_check_start(lan_web_ready);
    esp_err_t pm_err = power_policy_init();
    if (pm_err != ESP_OK) {
        ESP_LOGW(TAG, "power policy unavailable (%s)", esp_err_to_name(pm_err));
    }
    char power_status[48];
    power_policy_status(power_status, sizeof(power_status));
    ESP_LOGI(TAG, "clock %s", power_status);

    esp_reset_reason_t reset_reason = esp_reset_reason();
    if (s_boot_magic != BOOT_MAGIC) {
        s_boot_magic = BOOT_MAGIC;
        s_boot_fail = 0;
    }
    /* A USB/JTAG reset is not a crash: it happens every time the host opens the
     * CDC port, i.e. exactly when somebody is debugging the board. Counting it
     * as a boot failure would drop the device into safe mode after three log
     * captures. Only the resets the firmware did not ask for are failures. */
    bool intentional_reset = reset_reason == ESP_RST_SW || reset_reason == ESP_RST_EXT ||
                             reset_reason == ESP_RST_DEEPSLEEP || reset_reason == ESP_RST_USB ||
                             reset_reason == ESP_RST_JTAG;
    if (intentional_reset) s_boot_fail = 0;
    else s_boot_fail++;

    leds_init();

    esp_err_t nerr;
    while ((nerr = nvs_flash_init()) != ESP_OK) {
        ESP_LOGE(TAG, "NVS init failed: %s; startup is held for safe recovery",
                 esp_err_to_name(nerr));
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
    esp_err_t reset_err;
    while ((reset_err = factory_reset_recover()) != ESP_OK) {
        ESP_LOGE(TAG, "factory-reset recovery failed: %s; startup is held",
                 esp_err_to_name(reset_err));
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
    esp_err_t cfg_err = cfg_init();
    if (cfg_err != ESP_OK) {
        ESP_LOGE(TAG, "configuration load failed: %s; startup is held", esp_err_to_name(cfg_err));
        for (;;) vTaskDelay(pdMS_TO_TICKS(5000));
    }
    peer_mark_init();
    esp_err_t storage_err = storage_mount();
    if (storage_err != ESP_OK) ESP_LOGE(TAG, "storage unavailable: %s", esp_err_to_name(storage_err));
    /* Pending events (SMS/call notices the outage could not forward) are restored
     * before any traffic, so a restart does not lose them. */
    if (sms_spool_start() != ESP_OK) ESP_LOGE(TAG, "pending-event spool unavailable");

    const app_cfg_t *cfg = cfg_get();
    feishu_cfg_t fcfg = {0};
    strlcpy(fcfg.app_id, cfg->app_id, sizeof(fcfg.app_id));
    strlcpy(fcfg.app_secret, cfg->app_secret, sizeof(fcfg.app_secret));
    strlcpy(fcfg.open_id, cfg->open_id, sizeof(fcfg.open_id));
    strlcpy(fcfg.chat_id, cfg->chat_id, sizeof(fcfg.chat_id));
    feishu_init(&fcfg);

    esp_chip_info_t ci;
    esp_chip_info(&ci);
    uint32_t flash = 0;
    esp_flash_get_size(NULL, &flash);

    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);

    printf("\n\n=== newSMSForward bring-up ===\n");
    printf("chip %d core(s) rev %d, flash %lu MB, mac %02X:%02X:%02X:%02X:%02X:%02X\n",
           ci.cores, ci.revision, (unsigned long)(flash / (1024 * 1024)),
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    printf("boot #%lu, reset reason %d\n", (unsigned long)s_boot_fail,
           (int)esp_reset_reason());

    if (s_boot_fail >= 3) {
        s_safe_mode = true;
        printf("SAFE MODE (boot failure x%lu): console and local recovery only\n",
               (unsigned long)s_boot_fail);
    }

    board_led_set(PIN_LED1, 1);

    for (int i = 0; i < MODEM_COUNT; i++) {
        s_identity_lock[i] = xSemaphoreCreateMutex();
        esp_err_t err = modem_init(&s_modems[i], i);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "modem%d init failed: %s", i + 1, esp_err_to_name(err));
        }
    }

    console_start(s_modems);

    board_led_set(PIN_LED1, 0);
    board_led_set(PIN_LED2, 1);
    vTaskDelay(pdMS_TO_TICKS(100));
    board_led_set(PIN_LED2, 0);

    ESP_LOGI(TAG, "ready, type 'help' then 'pa'");
    cmd_init(s_modems);
    esp_err_t rpc_err = rpc_init();
    if (rpc_err != ESP_OK) ESP_LOGE(TAG, "RPC init failed: %s", esp_err_to_name(rpc_err));
    cmd_set_slot(0, cfg->slot_name[0], cfg->slot_num[0]);
    cmd_set_slot(1, cfg->slot_name[1], cfg->slot_num[1]);
#if SMSF_DEFER_WORKERS_UNTIL_SETUP
    /* A stored setup flag with empty credentials means the NVS write was torn, or
     * a factory reset only got half way: booting into forwarding mode with no
     * Wi-Fi would leave the device unreachable over the air. Treat it as "not
     * provisioned" and keep the Bluetooth transport available. */
    bool provisioned = cfg_setup_done() && cfg->wifi_ssid[0] && cfg->app_id[0] &&
                       cfg->app_secret[0];
    if (cfg_setup_done() && !provisioned)
        ESP_LOGW(TAG, "setup flag is set but the credentials are missing; staying in provisioning mode");
#endif
    if (!s_safe_mode) {
#if SMSF_DEFER_WORKERS_UNTIL_SETUP
        if (provisioned) {
            workers_start();
        } else if (xTaskCreate(setup_wait_task, "setup_wait", 4096, NULL, 3, NULL) != pdPASS) {
            ESP_LOGE(TAG, "cannot start the setup supervisor; workers stay off");
        }
#else
        workers_start();
#endif
    }
#if SMSF_DEFER_WORKERS_UNTIL_SETUP
    /* On the internal-RAM board Bluetooth is only the provisioning transport:
     * once the setup is verified the supervisor releases it and starts the
     * workers in place. A factory reset brings the provisioning mode back. */
    if (!provisioned) ble_start();
#else
    ble_start();
#endif
    if (storage_err == ESP_OK && rpc_err == ESP_OK && !s_safe_mode)
        firmware_boot_check_ready();
}
