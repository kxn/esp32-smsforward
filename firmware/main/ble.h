#pragma once

#include <stdbool.h>
#include "esp_err.h"

esp_err_t ble_start(void);
bool ble_connected(void);
/* True while the NimBLE host is running, so the setup supervisor can wait for
 * the stack to actually release its memory before starting the workers. */
bool ble_active(void);
void ble_lockdown(void); /* Shut down BLE after persisting setup completion. */
