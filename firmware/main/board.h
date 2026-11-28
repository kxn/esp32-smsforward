#pragma once

#include "driver/gpio.h"
#include "driver/uart.h"

/* Pin map for one ML307A module on the carrier board.
 *
 * tx/rx are the ESP32-side UART pins (tx is the ESP output), rst is the
 * module enable/reset line. The mapping itself is board specific and lives in
 * the per-board headers under boards/, everything else in the firmware is
 * board agnostic. */
typedef struct {
    uart_port_t uart;
    int tx;
    int rx;
    int rst;
    const char *name;
} modem_pin_t;

#include "sdkconfig.h"
#include "board_identity.h"

#if CONFIG_IDF_TARGET_ESP32S3
#include "boards/dual_ml307a_s3.h"
#elif CONFIG_IDF_TARGET_ESP32C3
#include "boards/dual_ml307a_c3.h"
#else
#error "Select a verified board pin map before building for this target."
#endif

/* Level the modem enable/reset line rests at once the module is running.
 * The S3 carrier board idles it low after a high reset pulse; the C3 carrier
 * board keeps it high as a power enable. The boot probe re-learns whichever
 * polarity actually answers and stores the result in NVS. */
#ifndef SMSF_MODEM_EN_IDLE_LEVEL
#define SMSF_MODEM_EN_IDLE_LEVEL 0
#endif

/* Some carrier boards wire no status LED to the SoC (-1 pin). */
#ifndef PIN_LED1
#define PIN_LED1 -1
#endif
#ifndef PIN_LED2
#define PIN_LED2 -1
#endif

#define BOARD_HAS_LED1 (PIN_LED1 >= 0)
#define BOARD_HAS_LED2 (PIN_LED2 >= 0)

static inline void board_led_set(int pin, int level)
{
    if (pin >= 0) gpio_set_level((gpio_num_t)pin, level);
}

/* Runtime pin-map discovery result.
 *
 * Some carrier boards label the modem UART pair from the module side, and the
 * enable line can be a power enable or a reset. Both are verifiable at boot by
 * trial, so the first successful combination is cached in NVS and reused on
 * later boots. The enable level is stored absolute (0/1) rather than as "inverted
 * from the board default", so changing the default in a later release cannot
 * flip the meaning of a cached entry. Each modem carries its own valid bit:
 * caching modem 1 must not make modem 2 look cached. */
typedef struct {
    uint8_t swap_mask;    /* bit 0..1: modem 1/2 UART TX/RX swapped */
    uint8_t en_high_mask; /* bit 0..1: modem 1/2 enable line idle level (1 = high) */
    uint8_t valid_mask;   /* bit 0..1: the two masks above describe this modem */
} board_pin_probe_t;

bool board_pin_probe_load(board_pin_probe_t *probe);
void board_pin_probe_save(const board_pin_probe_t *probe);
