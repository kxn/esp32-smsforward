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

/* A quoted reply is routed back through the message map, so a mapping must
 * outlive the few minutes it takes a person to read the notification and
 * answer it. The map is finite and strictly oldest-first, which means a burst
 * of traffic used to evict the very mappings still on screen. Records younger
 * than this are no longer evictable: the store reports a failed note instead,
 * the SMS is parked, and the retry lands once the record has aged out. */
#ifndef SMSF_MAP_MIN_ENTRY_AGE_S
#define SMSF_MAP_MIN_ENTRY_AGE_S 600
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
 * card is probed again (see the console "powercycle" command). Both boards use
 * the long hold: they carry the same carrier board and the same ML307A modules,
 * so the S3 hits the same wedged SIM interface, and 1.4 s once per power cycle
 * is cheaper than a modem that never comes back. */

/* Buffer and task-stack budgets. They come from Kconfig so the two boards are
 * visible in one place instead of hiding in #if blocks: the PSRAM board takes
 * the large defaults, the board with only internal RAM takes the small ones,
 * and `idf.py menuconfig` shows both. Host test builds have no sdkconfig and
 * fall back to the PSRAM board's numbers.
 *
 * Sizing notes worth keeping in mind when tuning these:
 *   - The AT response buffer only ever holds AT replies plus URCs, so a small
 *     one is still far above the longest single reply (a concatenated SMS is
 *     read one part at a time, and MMS payloads are read with AT+MIPRD into the
 *     fetch task's own buffer).
 *   - Every task that posts to Feishu needs room for a full TLS handshake on
 *     its own stack: the modem worker, the console (fsend), the spool (replay),
 *     the websocket event handler and the httpd task all qualify.
 *   - The ring worker measured 928 B and the spool worker 1 608 B before the
 *     replay path was added; the spool number is what forced its stack up.
 */
#ifdef ESP_PLATFORM
#define SMSF_MODEM_RESP_MAX CONFIG_SMSF_MODEM_RESP_MAX
#define SMSF_MODEM_LINE_MAX CONFIG_SMSF_MODEM_LINE_MAX
#define SMSF_MODEM_UART_RX CONFIG_SMSF_MODEM_UART_RX
#define SMSF_MODEM_UART_TX CONFIG_SMSF_MODEM_UART_TX
#define SMSF_MODEM_RX_TASK_STACK CONFIG_SMSF_MODEM_RX_TASK_STACK
#define SMSF_CONSOLE_TASK_STACK CONFIG_SMSF_CONSOLE_TASK_STACK
#define SMSF_CONSOLE_RX_BUF CONFIG_SMSF_CONSOLE_RX_BUF
#define SMSF_CONSOLE_TX_BUF CONFIG_SMSF_CONSOLE_TX_BUF
#define SMSF_NET_TASK_STACK CONFIG_SMSF_NET_TASK_STACK
#define SMSF_HEALTH_TASK_STACK CONFIG_SMSF_HEALTH_TASK_STACK
#define SMSF_NET_SUPERVISOR_STACK CONFIG_SMSF_NET_SUPERVISOR_STACK
#define SMSF_SMS_ASSEMBLY_MAX_BYTES CONFIG_SMSF_SMS_ASSEMBLY_MAX_BYTES
#define SMSF_LAN_RPC_RESPONSE_MAX CONFIG_SMSF_LAN_RPC_RESPONSE_MAX
#define SMSF_FEISHU_WS_TASK_STACK CONFIG_SMSF_FEISHU_WS_TASK_STACK
#define SMSF_FEISHU_WS_BUFFER CONFIG_SMSF_FEISHU_WS_BUFFER
#define SMSF_FEISHU_EVENT_TASK_STACK CONFIG_SMSF_FEISHU_EVENT_TASK_STACK
#define SMSF_LAN_HTTPD_STACK CONFIG_SMSF_LAN_HTTPD_STACK
#define SMSF_SMS_RING_TASK_STACK CONFIG_SMSF_SMS_RING_TASK_STACK
#define SMSF_SPOOL_TASK_STACK CONFIG_SMSF_SPOOL_TASK_STACK
#define SMSF_SMS_TIMER_TASK_STACK CONFIG_SMSF_SMS_TIMER_TASK_STACK
#define SMSF_BLE_CMD_TASK_STACK CONFIG_SMSF_BLE_CMD_TASK_STACK
#define SMSF_LAN_MIN_FREE_HEAP CONFIG_SMSF_LAN_MIN_FREE_HEAP
#define SMSF_LAZY_CONSOLE CONFIG_SMSF_LAZY_CONSOLE
#define SMSF_HANDOVER_MIN_FREE CONFIG_SMSF_HANDOVER_MIN_FREE
#define SMSF_HANDOVER_MIN_BLOCK CONFIG_SMSF_HANDOVER_MIN_BLOCK
#define SMSF_BLE_MIN_FREE_HEAP CONFIG_SMSF_BLE_MIN_FREE_HEAP
#define SMSF_BLE_MIN_BLOCK CONFIG_SMSF_BLE_MIN_BLOCK
#define SMSF_MODEM_EN_HOLD_MS CONFIG_SMSF_MODEM_EN_HOLD_MS
#else
/* Host test builds: model the PSRAM board. */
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
#define SMSF_FEISHU_WS_TASK_STACK 8192
#define SMSF_FEISHU_WS_BUFFER 8192
#define SMSF_FEISHU_EVENT_TASK_STACK 16384
#define SMSF_LAN_HTTPD_STACK 8192
#define SMSF_SMS_RING_TASK_STACK 12288
#define SMSF_SPOOL_TASK_STACK 12288
#define SMSF_SMS_TIMER_TASK_STACK 3072
#define SMSF_BLE_CMD_TASK_STACK 6144
#define SMSF_LAN_MIN_FREE_HEAP 0
#define SMSF_LAZY_CONSOLE 0
#define SMSF_HANDOVER_MIN_FREE 0
#define SMSF_HANDOVER_MIN_BLOCK 0
#define SMSF_BLE_MIN_FREE_HEAP 0
#define SMSF_BLE_MIN_BLOCK 0
#define SMSF_MODEM_EN_HOLD_MS 1500
#endif

/* Both boards carry the same two slots. The poller parses AT replies and builds
 * the SIM identity strings, and a C3 run with 3 KiB overflowed in it, so this
 * stays at the size that was measured to hold. */
#define SMSF_SLOT_STATUS_TASK_STACK 4096

/* Bring-up sequencing for a board whose heap cannot hold everything at once.
 *
 * The ESP32-C3 has ~185 KiB of heap and no PSRAM. A NimBLE controller plus host
 * costs roughly 60 KiB, and the Wi-Fi driver plus a TLS session another ~60 KiB,
 * so the provisioning radio and the forwarding stack must not overlap: until the
 * setup is complete only Bluetooth runs, and the SMS/network workers start once
 * the configuration exists (BLE then shuts down and gives its memory back).
 * The ESP32-S3 board has PSRAM and starts everything at boot as before. */
/* A live websocket session costs far more internal RAM than the SMS pipeline on
 * a board without PSRAM; see the Kconfig help text. */
#if defined(CONFIG_SMSF_FEISHU_WS)
#define SMSF_FEISHU_WS 1
#else
#define SMSF_FEISHU_WS 0
#endif

/* With no websocket the bot's chat is polled; this is the command latency. */
#define SMSF_FEISHU_POLL_TASK_STACK 8192

#ifdef CONFIG_SMSF_FEISHU_POLL_SECONDS
#define SMSF_FEISHU_POLL_MS ((int64_t)CONFIG_SMSF_FEISHU_POLL_SECONDS * 1000)
#else
#define SMSF_FEISHU_POLL_MS 15000
#endif

#if defined(CONFIG_SMSF_DEFER_WORKERS)
#define SMSF_DEFER_WORKERS_UNTIL_SETUP 1
#else
#define SMSF_DEFER_WORKERS_UNTIL_SETUP 0
#endif

/* The ESP32-C3 BLE controller allocates one large DMA-capable block while
 * initialising and aborts the firmware from its own error path when a later
 * allocation fails, so the host is only started when the whole budget is
 * really available (SMSF_BLE_MIN_* above, from Kconfig). The PSRAM board keeps a
 * low tripwire instead of zero: it never comes close to the limit in practice,
 * but the check turns a hypothetical low-memory boot into a deferred start
 * rather than a panic in the closed-source controller. */

/* Diagnostic counters are only read through telemetry; they are cheap. */
#ifndef SMSF_MODEM_TASK_STACK
#if defined(CONFIG_SMSF_MODEM_TASK_STACK)
#define SMSF_MODEM_TASK_STACK CONFIG_SMSF_MODEM_TASK_STACK
#else
#define SMSF_MODEM_TASK_STACK 24576
#endif
#endif

/* Duplicate-suppression caches. Both are plain static arrays, so shrinking them
 * buys internal SRAM for the heap: the C3 keeps the last 32 journalled SMS and
 * the last 8 Feishu event ids, which is far more than the retry window needs. */
#ifndef SMSF_SMS_SEEN_CAP
#if defined(CONFIG_SMSF_SMS_SEEN_CAP)
#define SMSF_SMS_SEEN_CAP CONFIG_SMSF_SMS_SEEN_CAP
#else
#define SMSF_SMS_SEEN_CAP 512
#endif
#endif

#ifndef SMSF_PEER_MARK_CACHE
#if defined(CONFIG_SMSF_PEER_MARK_CACHE)
#define SMSF_PEER_MARK_CACHE CONFIG_SMSF_PEER_MARK_CACHE
#else
#define SMSF_PEER_MARK_CACHE 32
#endif
#endif

#ifndef SMSF_EVENT_DEDUP_SIZE
#if defined(CONFIG_SMSF_EVENT_DEDUP_SIZE)
#define SMSF_EVENT_DEDUP_SIZE CONFIG_SMSF_EVENT_DEDUP_SIZE
#else
#define SMSF_EVENT_DEDUP_SIZE 64
#endif
#endif


