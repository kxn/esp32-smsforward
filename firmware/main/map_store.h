#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "smsf_caps.h"

/* RAM and flash bounded: see smsf_caps.h / Kconfig (smaller on the C3 board). */
#define MAP_STORE_CAPACITY SMSF_MAP_STORE_CAPACITY

/* Consecutive write failures tolerated before the store short-circuits writes,
 * and the number of attempted writes between the single probe writes that are
 * still allowed while short-circuited. */
#define MAP_STORE_FAIL_LATCH 8
#define MAP_STORE_RETRY_EVERY 32

bool map_store_init(const char *path);
bool map_store_find_message(const char *record_id, char *message_id, size_t capacity);
bool map_store_identity_path(const char *path, char *out, size_t out_len);
bool map_store_note(const char *msg_id, int slot, const char *peer, const char *record_id);
/* True when the last refused note failed only because every record is younger
 * than SMSF_MAP_MIN_ENTRY_AGE_S. The record is not stored, but the caller does
 * not need to park and resend the message: the table will accept it later. */
bool map_store_note_deferred(void);

bool map_store_note_sim(const char *msg_id, int slot, const char *peer,
                        const char *record_id, const char *iccid);
bool map_store_healthy(void);
bool map_store_lookup(const char *msg_id, int *slot, char *peer, size_t peer_len,
                      char *record_id, size_t record_id_len);
bool map_store_lookup_sim(const char *msg_id, int *slot, char *peer, size_t peer_len,
                          char *record_id, size_t record_id_len,
                          char *iccid, size_t iccid_len);
bool map_store_clear(void);
