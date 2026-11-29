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
/* The Feishu client runs the TLS handshake and the event callback on these
 * stacks; both were sized from the S3 numbers. */
#define SMSF_FEISHU_WS_TASK_STACK 8192
#define SMSF_FEISHU_WS_BUFFER 8192
#define SMSF_FEISHU_EVENT_TASK_STACK 16384
#define SMSF_LAN_HTTPD_STACK 8192
#define SMSF_SMS_RING_TASK_STACK 12288
#define SMSF_SPOOL_TASK_STACK 12288
#define SMSF_SMS_TIMER_TASK_STACK 3072
#define SMSF_LAN_MIN_FREE_HEAP 0
#define SMSF_LAZY_CONSOLE 0
#else
#define SMSF_MODEM_RESP_MAX 2048
#define SMSF_MODEM_LINE_MAX 1024
#define SMSF_MODEM_UART_RX 1536
#define SMSF_MODEM_UART_TX 512
#define SMSF_MODEM_RX_TASK_STACK 3072
/* The console task can post to Feishu too (the fsend command), so it needs the
 * same TLS headroom as the other posting paths. */
#define SMSF_CONSOLE_TASK_STACK 8192
#define SMSF_CONSOLE_RX_BUF 1024
#define SMSF_CONSOLE_TX_BUF 1024
/* net_task fetches the websocket endpoint over HTTPS, so a whole TLS handshake
 * (ECDSA verify + SHA-512) runs on this stack; 4 KiB overflowed it on hardware. */
#define SMSF_NET_TASK_STACK 6144
#define SMSF_HEALTH_TASK_STACK 3584
#define SMSF_NET_SUPERVISOR_STACK 3584
/* The longest real notification that needs joining is well under 4 KiB even as
 * UTF-8; a shorter assembly window is a clean truncation, not a lost message. */
#define SMSF_SMS_ASSEMBLY_MAX_BYTES 4608
#define SMSF_LAN_RPC_RESPONSE_MAX 5120
/* Feishu events are one JSON object each; 8 KiB of websocket receive buffer
 * still holds two full-size frames of a chat message batch. */
#define SMSF_FEISHU_WS_TASK_STACK 6144
#define SMSF_FEISHU_WS_BUFFER 4096
/* The websocket event handler answers commands itself, so it runs a full TLS
 * handshake on its own stack. A 4 KiB stack overflowed the moment a real
 * command arrived, which is why this one matches the net task above. */
#define SMSF_FEISHU_EVENT_TASK_STACK 8192
/* The LAN page does its JSON building and logging on the httpd task; a page
 * load with two RPC calls overflowed a 4 KiB stack on the C3. */
#define SMSF_LAN_HTTPD_STACK 8192
/* Both workers were sized for the PSRAM board. Measured high-water use on the
 * C3 is 928 B (ring) and 1 608 B (spool), so 3 KiB still leaves more than a
 * kilobyte of slack and keeps 6 KiB for the TLS handshake instead. */
#define SMSF_SMS_RING_TASK_STACK 3072
/* The spool task is the one that replays parked messages, and replaying means
 * posting over HTTPS, so this stack has to carry a TLS handshake. 2.5 KiB only
 * covered the park path and crashed on the first replay after a phone call. */
#define SMSF_SPOOL_TASK_STACK 8192
/* The two SMS timer tasks only reformat a PDU and retry a send. */
#define SMSF_SMS_TIMER_TASK_STACK 2048
/* The management server (task stack + sockets + request buffers) is started only
 * with this much internal heap in hand; it keeps a TLS session to the upstream
 * from starving when the two overlap on a PSRAM-less board. */
#define SMSF_LAN_MIN_FREE_HEAP (12 * 1024)
/* Attach the USB console only when a host shows up: 8 KiB of stack plus two
 * 1 KiB USB buffers are worth more to TLS on a board without PSRAM. */
#define SMSF_LAZY_CONSOLE 1
/* Handing over from provisioning to forwarding in place: after the BLE stack is
 * torn down the heap must come back to roughly its boot value, otherwise the
 * supervisor reboots instead. Measured recovery on hardware is about 100 KiB
 * free, so 80 KiB is a floor rather than a target. */
#define SMSF_HANDOVER_MIN_FREE (80 * 1024)
#define SMSF_HANDOVER_MIN_BLOCK (20 * 1024)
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

/* 4 KiB is plenty for the JSON-over-GATT shim, 6 KiB is the long-standing value
 * on the PSRAM board. */
#if SMSF_ROOMY_RAM
#define SMSF_BLE_CMD_TASK_STACK 6144
#else
#define SMSF_BLE_CMD_TASK_STACK 4096
#endif

