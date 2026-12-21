# Mac IIpi ESP32-C6 Tailscale Bridge

Firmware for the Adafruit Fruit Jam's onboard **ESP32-C6-MINI-1** co-processor.
It connects to Wi-Fi, joins your Tailscale tailnet using
[TailTiny](https://github.com/Asimmirzac/tailtiny) (no PSRAM required), and
bridges outbound/inbound TCP streams to the RP2350's virtual Hayes modem
(`.AIn`/`.AOut`) over SPI1.

## Fruit Jam Pinout (Verified from Schematic)

| Signal | RP2350B GPIO | ESP32-C6 GPIO |
| --- | --- | --- |
| SCK | 30 (`SPI1_SCK`) | 22 |
| MOSI | 31 (`SPI1_TX`) | 21 |
| MISO | 28 (`SPI1_RX`) | 6 (via `IC1` buffer) |
| CS | 46 (`ESP_CS`) | 7 |
| READY/BUSY | 3 (`ESP_BUSY`) | 18 |
| RESET | 22 (`PERIPH_RST`) | EN (shared with TLV320 DAC) |
| BOOT/IRQ | 23 (`I2S_ESP_IRQ`) | 9 (`BOOT9`) |

## Building (ESP-IDF v5.3.2+)

```sh
# 1. Fetch TailTiny component
git clone --depth=1 https://github.com/Asimmirzac/tailtiny /tmp/tailtiny
mkdir -p components
cp -r /tmp/tailtiny/components/tailtiny components/

# 2. Build for ESP32-C6
. ~/esp/esp-idf/export.sh
idf.py set-target esp32c6
idf.py build
```

## Flashing onto Fruit Jam's ESP32-C6

1. Build and flash the repo's USB-UART passthrough onto the RP2350 (either over
   SWD with `probe-rs download --chip RP235x tools/esp_passthrough/build/esp_passthrough.elf`,
   or by copying `tools/esp_passthrough/build/esp_passthrough.uf2` onto the
   RP2350 `BOOTSEL` drive).  It implements standard `esptool` DTR/RTS auto-reset
   on `GPIO 22` (`EN`) and `GPIO 23` (`BOOT9`).
2. Connect the Fruit Jam's USB-C port to your computer and flash the ESP32-C6:
   ```sh
   . ~/esp/esp-idf/export.sh
   idf.py -p /dev/cu.usbmodem* flash monitor
   ```
3. Reflash `build/mac-iipi.uf2` (or via SWD `probe-rs download --chip RP235x build/mac-iipi.elf`).

## Configuring `mac030/wifi.txt` on the SD Card

Create `mac030/wifi.txt` on your microSD card:

```ini
ssid=YourWiFiName
pass=YourWiFiPassword
tailscale_key=tskey-auth-xxxxxxxxxxxx
hostname=mac-iipi-1
listen=2323
peer=100.64.0.2:2323
book=5551234=100.64.0.2:2323
book=5550022=mac-studio:22
```

In System 7 (ZTerm), type `AT+STATUS` to see Wi-Fi and Tailscale status/VPN IP.
In Warcraft II, choose **Modem**, set one Fruit Jam to **Wait for Call**
(`ATS0=1` / `ATA`), and dial `5551234` (or `friend-hostname:2323`) from the other.
