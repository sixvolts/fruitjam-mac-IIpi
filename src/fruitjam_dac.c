/* The Fruit Jam's TLV320DAC3100 (I2C 0x18 on GPIO 20/21, reset on GPIO 22),
 * set up for I2S in on GPIO 24-27 and out to the headphones and speaker.
 * From pico-mac's main.c. */
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/i2c.h"
#include "fruitjam_dac.h"

#define I2C_ADDR 0x18

static bool dac_i2c_ok = true;

static void writeRegister(uint8_t reg, uint8_t value) {
  if (!dac_i2c_ok)
    return;
  uint8_t buf[2] = { reg, value };
  int res = i2c_write_timeout_us(i2c0, I2C_ADDR, buf, sizeof(buf), /* nostop */ false, 1000);
  if (res != 2) {
    printf("fruitjam_dac: i2c write reg 0x%02x failed (res=%d)\n", reg, res);
    dac_i2c_ok = false;
  }
}

static uint8_t readRegister(uint8_t reg) {
  if (!dac_i2c_ok)
    return 0;
  uint8_t buf[1] = { reg };
  int res = i2c_write_timeout_us(i2c0, I2C_ADDR, buf, sizeof(buf), /* nostop */ true, 1000);
  if (res != 1) {
    printf("fruitjam_dac: i2c write-addr reg 0x%02x failed (res=%d)\n", reg, res);
    dac_i2c_ok = false;
    return 0;
  }
  res = i2c_read_timeout_us(i2c0, I2C_ADDR, buf, sizeof(buf), /* nostop */ false, 1000);
  if (res != 1) {
    printf("fruitjam_dac: i2c read reg 0x%02x failed (res=%d)\n", reg, res);
    dac_i2c_ok = false;
    return 0;
  }
  return buf[0];
}

static void modifyRegister(uint8_t reg, uint8_t mask, uint8_t value) {
  uint8_t current = readRegister(reg);
  uint8_t new_value = (current & ~mask) | (value & mask);
  writeRegister(reg, new_value);
}

static void setPage(uint8_t page) {
  writeRegister(0x00, page);
}


static void Wire_begin(void) {
    i2c_init(i2c0, 100000);
    gpio_set_function(20, GPIO_FUNC_I2C);
    gpio_set_function(21, GPIO_FUNC_I2C);
}


bool fruitjam_dac_init(void)
{
  dac_i2c_ok = true;
#ifdef ADAFRUIT_FRUIT_JAM_WIFI_CS_PIN
  /* Shared PERIPH_RESET (GPIO 22) also releases the ESP32-C6 Wi-Fi chip from
   * reset; park its SPI/handshake lines cleanly so nothing floats. */
  gpio_init(ADAFRUIT_FRUIT_JAM_WIFI_CS_PIN);
  gpio_set_dir(ADAFRUIT_FRUIT_JAM_WIFI_CS_PIN, GPIO_OUT);
  gpio_put(ADAFRUIT_FRUIT_JAM_WIFI_CS_PIN, true);
  const uint wifi_inputs[] = {
    ADAFRUIT_FRUIT_JAM_WIFI_SCK_PIN,
    ADAFRUIT_FRUIT_JAM_WIFI_MOSI_PIN,
    ADAFRUIT_FRUIT_JAM_WIFI_MISO_PIN,
    ADAFRUIT_FRUIT_JAM_WIFI_ACK_PIN,
    ADAFRUIT_FRUIT_JAM_I2S_ESP_IRQ_PIN,
  };
  for (size_t i = 0; i < count_of(wifi_inputs); i++) {
    gpio_init(wifi_inputs[i]);
    gpio_set_dir(wifi_inputs[i], GPIO_IN);
    gpio_pull_down(wifi_inputs[i]);
  }
#endif
  gpio_init(ADAFRUIT_FRUIT_JAM_PERIPH_RESET_PIN);
  gpio_set_dir(ADAFRUIT_FRUIT_JAM_PERIPH_RESET_PIN, true);
  gpio_put(ADAFRUIT_FRUIT_JAM_PERIPH_RESET_PIN, false);
  sleep_ms(2);
  gpio_put(ADAFRUIT_FRUIT_JAM_PERIPH_RESET_PIN, true); // bring DAC out of hardware reset

  Wire_begin();
  sleep_ms(5);

  printf("initialize codec\n");

  // Reset codec
  setPage(0);
  writeRegister(0x01, 0x01);
  if (!dac_i2c_ok)
    return false;
  sleep_ms(10);

  // Interface Control (I2S, 16-bit)
  modifyRegister(0x1B, 0xC0, 0x00);
  modifyRegister(0x1B, 0x30, 0x00);

  // Clock MUX and PLL settings for 22,050 Hz (BCLK = 705.6 kHz):
  // P=1, R=4, J=32, D=0 -> PLL_CLK = 90.3168 MHz (within 80-110 MHz spec)
  // NDAC=16, MDAC=2, DOSR=128 -> DAC_FS = 90.3168 MHz / (16 * 2 * 128) = 22,050 Hz
  modifyRegister(0x04, 0x03, 0x03); // CODEC_CLKIN = PLL_CLK
  modifyRegister(0x04, 0x0C, 0x04); // PLL_CLKIN = BCLK

  writeRegister(0x06, 0x20); // PLL J = 32
  writeRegister(0x08, 0x00); // PLL D LSB
  writeRegister(0x07, 0x00); // PLL D MSB

  modifyRegister(0x05, 0x0F, 0x04); // PLL R = 4
  modifyRegister(0x05, 0x70, 0x10); // PLL P = 1

  // DAC Clock Dividers (DAC3100 has no ADC, so NADC/MADC are omitted)
  modifyRegister(0x0B, 0x7F, 0x10); // NDAC = 16
  modifyRegister(0x0B, 0x80, 0x80); // NDAC power up

  modifyRegister(0x0C, 0x7F, 0x02); // MDAC = 2
  modifyRegister(0x0C, 0x80, 0x80); // MDAC power up

  // PLL Power Up
  modifyRegister(0x05, 0x80, 0x80);

  // Headset and GPIO Config
  setPage(1);
  modifyRegister(0x2e, 0xFF, 0x0b);
  setPage(0);
  modifyRegister(0x43, 0x80, 0x80); // Headset Detect
  modifyRegister(0x30, 0x80, 0x80); // INT1 Control
  modifyRegister(0x33, 0x3C, 0x14); // GPIO1


  // DAC Setup
  modifyRegister(0x3F, 0xC0, 0xC0);

  // DAC Routing
  setPage(1);
  modifyRegister(0x23, 0xC0, 0x40);
  modifyRegister(0x23, 0x0C, 0x04);

  // DAC Volume Control
  setPage(0);
  modifyRegister(0x40, 0x0C, 0x00);
  writeRegister(0x41, 0x0); // Left DAC Vol, 0dB
  writeRegister(0x42, 0x0); // Right DAC Vol, 0dB

  // Headphone and Speaker Setup
  setPage(1);
  modifyRegister(0x1F, 0xC0, 0xC0); // HP Driver Powered

  modifyRegister(0x28, 0x04, 0x04); // HP Left not muted
  modifyRegister(0x29, 0x04, 0x04); // HP Right not muted

  writeRegister(0x24, 50);  // Left Analog HP, -26 dB
  writeRegister(0x25, 50);  // Right Analog HP, -26 dB

  modifyRegister(0x28, 0x78, 0x00); // HP Left Gain, 0 db
  modifyRegister(0x29, 0x78, 0x00); // HP Right Gain, 0 db

  // Speaker Amp
  modifyRegister(0x20, 0x80, 0x80); // Amp enabled (0x80) disable with (0x00)
  modifyRegister(0x2A, 0x04, 0x04); // Not muted (0x04) mute with (0x00)
  modifyRegister(0x2A, 0x18, 0x08); // 0 dB gain
  writeRegister(0x26, 40);  // amp gain, -20.1 dB

  // Return to page 0
  setPage(0);

  if (!dac_i2c_ok)
    return false;
  printf("Audio I2C Initialization complete!\n");
  return true;
}

void fruitjam_dac_outputs(bool on)
{
  if (!dac_i2c_ok)
    return;
  setPage(1);
  if (on) {
    modifyRegister(0x28, 0x04, 0x04); // HP Left not muted
    modifyRegister(0x29, 0x04, 0x04); // HP Right not muted
    modifyRegister(0x2A, 0x04, 0x04); // Speaker not muted
  } else {
    modifyRegister(0x28, 0x04, 0x0); // HP Left muted
    modifyRegister(0x29, 0x04, 0x0); // HP Right muted
    modifyRegister(0x2A, 0x04, 0x0); // Speaker muted
  }
  setPage(0);
}
