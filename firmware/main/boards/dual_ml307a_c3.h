#pragma once

/* Dual ML307A carrier board with an ESP32-C3 (4 MB embedded flash, no PSRAM).
 *
 * Hardware wiring (as documented by the carrier board):
 *   SIM1: MODEM_TXD = GPIO6, MODEM_RXD = GPIO7, MODEM_EN = GPIO10
 *   SIM2: MODEM_TXD = GPIO3, MODEM_RXD = GPIO4, MODEM_EN = GPIO5
 *
 * The labels above describe the UART lines of the ESP32 side of each modem.
 * Because the two signal names can be read from either end of the wire, the
 * boot code verifies the direction with a self-probe: if "AT" is not answered
 * on the configured pins the modem tries the swapped TX/RX assignment before
 * giving up. That keeps the build usable even if a board revision silkscreens
 * the pair the other way around.
 *
 * Board specifics:
 *   - No PSRAM; see smsf_caps.h for the reduced cache capacities.
 *   - No status LEDs are wired to the SoC on this carrier board, so LED
 *     helpers are disabled below.
 *   - GPIO9 is the BOOT strapping pin (also wired to a button on most C3
 *     devkits); the firmware never drives it.
 *   - The USB Serial/JTAG peripheral is the console, so UART0/UART1 are both
 *     free for the modems.
 */

#define MODEM_COUNT 2

/* MODEM_EN is a power enable on this board: high keeps the module powered, a
 * low pulse power-cycles it. Verified on hardware with the pin probe. */
#define SMSF_MODEM_EN_IDLE_LEVEL 1

/* UART mapping. UART0/UART1 are both available because the console is the
 * USB Serial/JTAG peripheral. */
static const modem_pin_t MODEM_PINS[MODEM_COUNT] = {
    { UART_NUM_0, 6, 7, 10, "M1" },
    { UART_NUM_1, 3, 4, 5,  "M2" },
};

/* No discrete LEDs on this carrier board. */
#define PIN_LED1 (-1)
#define PIN_LED2 (-1)
#define PIN_BOOT 9
