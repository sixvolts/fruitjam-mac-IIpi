/* Adafruit Fruit Jam RP2350 -> ESP32-C6 USB-CDC UART bridge with automatic
 * esptool DTR/RTS reset + bootloader entry.
 *
 * Verified Fruit Jam schematic pins:
 *   GPIO 8  (UART1_TX) -> ESP32-C6 RXD0
 *   GPIO 9  (UART1_RX) <- ESP32-C6 TXD0 (via R28)
 *   GPIO 22 (PERIPH_RST) -> ESP32-C6 EN
 *   GPIO 23 (I2S_ESP_IRQ) -> ESP32-C6 IO9/BOOT9
 *   GPIO 46 (ESP_CS) -> HIGH (keeps IC1 MISO buffer hi-Z) */
#include <stdint.h>
#include <stdbool.h>
#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/uart.h"
#include "tusb.h"

#define PIN_UART_TX    8u
#define PIN_UART_RX    9u
#define PIN_ESP_RESET  22u
#define PIN_ESP_BOOT   23u
#define PIN_ESP_CS     46u
#define PIN_LED        29u

#define RX_RING_SIZE   4096u
#define RX_RING_MASK   (RX_RING_SIZE - 1u)

static volatile uint8_t uart_rx_ring[RX_RING_SIZE];
static volatile uint16_t uart_rx_head;
static volatile uint16_t uart_rx_tail;

static void on_uart1_rx(void)
{
	while (uart_is_readable(uart1)) {
		uint8_t c = (uint8_t)uart_getc(uart1);
		uint16_t next = (uint16_t)((uart_rx_head + 1u) & RX_RING_MASK);
		if (next != uart_rx_tail) {
			uart_rx_ring[uart_rx_head] = c;
			uart_rx_head = next;
		}
	}
}

/* Classic Espressif auto-reset truth table (matches esptool.py):
 *   DTR=0, RTS=0 -> EN=1, BOOT=1 (running)
 *   DTR=1, RTS=1 -> EN=1, BOOT=1 (running)
 *   DTR=0, RTS=1 -> EN=0, BOOT=1 (reset)
 *   DTR=1, RTS=0 -> EN=1, BOOT=0 (download mode) */
void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts)
{
	(void)itf;
	bool en = !(!dtr && rts);
	bool boot = !(dtr && !rts);
	gpio_put(PIN_ESP_BOOT, boot);
	gpio_put(PIN_ESP_RESET, en);
	gpio_put(PIN_LED, !boot);
}

void tud_cdc_line_coding_cb(uint8_t itf, cdc_line_coding_t const *p_line_coding)
{
	(void)itf;
	uint32_t baud = p_line_coding->bit_rate;
	if (baud < 1200u) baud = 115200u;
	if (baud > 2000000u) baud = 2000000u;
	uart_set_baudrate(uart1, baud);
}

int main(void)
{
	gpio_init(PIN_LED);
	gpio_set_dir(PIN_LED, GPIO_OUT);
	gpio_put(PIN_LED, 1);

	/* Keep ESP32 SPI CS deasserted so IC1 MISO buffer stays hi-Z */
	gpio_init(PIN_ESP_CS);
	gpio_set_dir(PIN_ESP_CS, GPIO_OUT);
	gpio_put(PIN_ESP_CS, 1);

	/* Release ESP32-C6 in normal run mode initially */
	gpio_init(PIN_ESP_BOOT);
	gpio_set_dir(PIN_ESP_BOOT, GPIO_OUT);
	gpio_put(PIN_ESP_BOOT, 1);

	gpio_init(PIN_ESP_RESET);
	gpio_set_dir(PIN_ESP_RESET, GPIO_OUT);
	gpio_put(PIN_ESP_RESET, 0);
	sleep_ms(10);
	gpio_put(PIN_ESP_RESET, 1);

	uart_init(uart1, 115200);
	gpio_set_function(PIN_UART_TX, GPIO_FUNC_UART);
	gpio_set_function(PIN_UART_RX, GPIO_FUNC_UART);
	uart_set_fifo_enabled(uart1, true);
	irq_set_exclusive_handler(UART1_IRQ, on_uart1_rx);
	irq_set_enabled(UART1_IRQ, true);
	uart_set_irq_enables(uart1, true, false);

	tusb_init();

	uint8_t buf[256];
	for (;;) {
		tud_task();

		/* USB -> ESP32-C6 UART1 */
		if (tud_cdc_available()) {
			uint32_t n = tud_cdc_read(buf, sizeof buf);
			for (uint32_t i = 0; i < n; i++)
				uart_putc_raw(uart1, (char)buf[i]);
		}

		/* ESP32-C6 UART1 -> USB */
		uint32_t avail_tx = tud_cdc_write_available();
		if (avail_tx > 0 && uart_rx_head != uart_rx_tail) {
			uint32_t count = 0;
			while (count < sizeof buf && count < avail_tx && uart_rx_head != uart_rx_tail) {
				buf[count++] = uart_rx_ring[uart_rx_tail];
				uart_rx_tail = (uint16_t)((uart_rx_tail + 1u) & RX_RING_MASK);
			}
			if (count > 0) {
				tud_cdc_write(buf, count);
				tud_cdc_write_flush();
			}
		}
	}
}
