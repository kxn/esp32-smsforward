#pragma once

/* Deployment capacities (RAM/Flash budgets) shared by the feature modules.
 *
 * The firmware supports two carrier boards:
 *   - ESP32-S3 dual-ML307A board: 8 MB flash + 8 MB octal PSRAM, so the
 *     caches below are large.
 *   - ESP32-C3 dual-ML307A board: 4 MB flash, internal SRAM only, so the same
 *     features run with much smaller caches.
 *
 * The values come from Kconfig (firmware/main/Kconfig) and default to the S3
 * sizes when the header is used outside an ESP-IDF build (host tests).
 */

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

/* Which budget to compile in. Host test builds model the PSRAM board: only the
 * ESP-IDF build of the small board has to live on internal RAM alone. */
#if defined(CONFIG_SPIRAM) || !defined(ESP_PLATFORM)
#define SMSF_ROOMY_RAM 1
#else
#define SMSF_ROOMY_RAM 0
#endif

#ifndef SMSF_SPOOL_CAPACITY
#if defined(CONFIG_SMSF_SPOOL_CAPACITY)
#define SMSF_SPOOL_CAPACITY CONFIG_SMSF_SPOOL_CAPACITY
#else
#define SMSF_SPOOL_CAPACITY 256
#endif
#endif

#ifndef SMSF_MAP_STORE_CAPACITY
#if defined(CONFIG_SMSF_MAP_STORE_CAPACITY)
#define SMSF_MAP_STORE_CAPACITY CONFIG_SMSF_MAP_STORE_CAPACITY
#else
#define SMSF_MAP_STORE_CAPACITY 512
#endif
#endif

/* Text kept per parked event (see sms_spool_core.h). */
#ifndef SMSF_SPOOL_TEXT_MAX
#if defined(CONFIG_SMSF_SPOOL_TEXT_MAX)
#define SMSF_SPOOL_TEXT_MAX CONFIG_SMSF_SPOOL_TEXT_MAX
#else
#define SMSF_SPOOL_TEXT_MAX 8448
#endif
#endif

/* Largest MMS body the device is willing to download/decode. The protocol
 * helpers in mms_policy.c cap their arithmetic with the same value, so a build
 * with a smaller budget simply rejects oversized messages early. */
#ifndef SMSF_MMS_BODY_MAX
#if defined(CONFIG_SMSF_MMS_BODY_MAX_KIB)
#define SMSF_MMS_BODY_MAX ((unsigned)CONFIG_SMSF_MMS_BODY_MAX_KIB * 1024u)
#else
#define SMSF_MMS_BODY_MAX (2u * 1024u * 1024u)
#endif
#endif

/* The enable-line idle level itself (SMSF_MODEM_EN_IDLE_LEVEL) belongs to the
 * board headers, which own the pin map; smsf_caps.h only owns how long it is
 * held off during a power cycle. */

/* How long the module's enable/reset line is held away from its running level
 * when the firmware power-cycles it. A short pulse only resets a healthy module;
 * a wedged SIM interface needs the supply drained for over a second before the
 * card is probed again (see the console "powercycle" command). */
#if SMSF_ROOMY_RAM
#define SMSF_MODEM_EN_HOLD_MS 120
#else
#define SMSF_MODEM_EN_HOLD_MS 1500
#endif

/* AT/console buffer budgets. A board with PSRAM can afford generous UART and
 * response buffers; a board without it keeps the same behaviour in a quarter of
 * the RAM. The response buffer only ever holds AT replies plus URCs, so the
 * smaller size is still far above the longest single reply (a concatenated SMS
 * is read one part at a time, and MMS payloads are read with AT+MIPRD into the
 * fetch task's own buffer). */
#if SMSF_ROOMY_RAM
#define SMSF_MODEM_RESP_MAX 8192
#define SMSF_MODEM_LINE_MAX 2304
#define SMSF_MODEM_UART_RX 4096
#define SMSF_MODEM_UART_TX 2048
#define SMSF_MODEM_RX_TASK_STACK 4096
#define SMSF_CONSOLE_TASK_STACK 16384
#define SMSF_CONSOLE_RX_BUF 2048
#define SMSF_CONSOLE_TX_BUF 2048
#define SMSF_NET_TASK_STACK 6144
#define SMSF_HEALTH_TASK_STACK 4096
#define SMSF_NET_SUPERVISOR_STACK 5120
#define SMSF_SMS_ASSEMBLY_MAX_BYTES 8192
#define SMSF_LAN_RPC_RESPONSE_MAX 8192
#define SMSF_SMS_RING_TASK_STACK 12288
#define SMSF_SPOOL_TASK_STACK 12288
#define SMSF_LAN_MIN_FREE_HEAP 0
#else
#define SMSF_MODEM_RESP_MAX 2048
#define SMSF_MODEM_LINE_MAX 1024
#define SMSF_MODEM_UART_RX 1536
#define SMSF_MODEM_UART_TX 512
#define SMSF_MODEM_RX_TASK_STACK 3072
#define SMSF_CONSOLE_TASK_STACK 8192
#define SMSF_CONSOLE_RX_BUF 1024
#define SMSF_CONSOLE_TX_BUF 1024
#define SMSF_NET_TASK_STACK 4096
#define SMSF_HEALTH_TASK_STACK 3584
#define SMSF_NET_SUPERVISOR_STACK 3584
/* The longest real notification that needs joining is well under 4 KiB even as
 * UTF-8; a shorter assembly window is a clean truncation, not a lost message. */
#define SMSF_SMS_ASSEMBLY_MAX_BYTES 4608
#define SMSF_LAN_RPC_RESPONSE_MAX 5120
/* Both workers were sized for the PSRAM board. Measured use on the C3 is under
 * 1 KiB (the PDU work happens in heap buffers), so half of that is still slack. */
#define SMSF_SMS_RING_TASK_STACK 6144
#define SMSF_SPOOL_TASK_STACK 6144
/* The management server (task stack + sockets + request buffers) is started only
 * with this much internal heap in hand; it keeps a TLS session to the upstream
 * from starving when the two overlap on a PSRAM-less board. */
#define SMSF_LAN_MIN_FREE_HEAP (12 * 1024)
#endif

/* Both boards carry the same two slots, and the status poller only formats AT
 * replies, so one size fits both. */
#define SMSF_SLOT_STATUS_TASK_STACK 4096

/* Bring-up sequencing for a board whose heap cannot hold everything at once.
 *
 * The ESP32-C3 has ~185 KiB of heap and no PSRAM. A NimBLE controller plus host
 * costs roughly 60 KiB, and the Wi-Fi driver plus a TLS session another ~60 KiB,
 * so the provisioning radio and the forwarding stack must not overlap: until the
 * setup is complete only Bluetooth runs, and the SMS/network workers start once
 * the configuration exists (BLE then shuts down and gives its memory back).
 * The ESP32-S3 board has PSRAM and starts everything at boot as before. */
#if defined(CONFIG_SMSF_DEFER_WORKERS)
#define SMSF_DEFER_WORKERS_UNTIL_SETUP 1
#else
#define SMSF_DEFER_WORKERS_UNTIL_SETUP 0
#endif

/* The ESP32-C3 BLE controller allocates one large DMA-capable block while
 * initialising and aborts the firmware from its own error path when a later
 * allocation fails, so the host is only started when the whole budget is
 * really available. Boards with PSRAM never come close to the limit. */
#if SMSF_ROOMY_RAM
#define SMSF_BLE_MIN_FREE_HEAP 0
#define SMSF_BLE_MIN_BLOCK 0
#else
#define SMSF_BLE_MIN_FREE_HEAP (60 * 1024)
#define SMSF_BLE_MIN_BLOCK (32 * 1024)
#endif

/* Diagnostic counters are only read through telemetry; they are cheap. */
#ifndef SMSF_MODEM_TASK_STACK
#if defined(CONFIG_SMSF_MODEM_TASK_STACK)
#define SMSF_MODEM_TASK_STACK CONFIG_SMSF_MODEM_TASK_STACK
#else
#define SMSF_MODEM_TASK_STACK 24576
#endif
#endif

/* Duplicate-suppression caches. Both are plain static arrays, so shrinking them
 * buys internal SRAM for the heap: the C3 keeps the last 64 journalled SMS and
 * the last 16 Feishu event ids, which is far more than the retry window needs. */
#ifndef SMSF_SMS_SEEN_CAP
#if defined(CONFIG_SMSF_SMS_SEEN_CAP)
#define SMSF_SMS_SEEN_CAP CONFIG_SMSF_SMS_SEEN_CAP
#else
#define SMSF_SMS_SEEN_CAP 512
#endif
#endif

#ifndef SMSF_EVENT_DEDUP_SIZE
#if defined(CONFIG_SMSF_EVENT_DEDUP_SIZE)
#define SMSF_EVENT_DEDUP_SIZE CONFIG_SMSF_EVENT_DEDUP_SIZE
#else
#define SMSF_EVENT_DEDUP_SIZE 64
#endif
#endif

/* 4 KiB is plenty for the JSON-over-GATT shim, 6 KiB is the long-standing value
 * on the PSRAM board. */
#if SMSF_ROOMY_RAM
#define SMSF_BLE_CMD_TASK_STACK 6144
#else
#define SMSF_BLE_CMD_TASK_STACK 4096
#endif

