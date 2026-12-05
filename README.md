# CYD Weather Station + WiFi Security Scanner

An ESP32 "Cheap Yellow Display" project with two screens, switched with the BOOT button:

1. **Weather:** animated conditions (sun, moon, clouds, rain, snow, storms, fog), live temperature, humidity, wind and the day's high/low, with a background that changes by weather and time of day.
2. **WiFi scanner:** a passive scan of nearby networks, color-coded by encryption type, with signal-strength bars and a count of weak networks.

<!-- Add a photo or short video of the device here: ![Weather screen](docs/weather.jpg) -->

## Hardware

- ESP32-32E "CYD" 2.8" touchscreen board (ILI9341 display, single USB-C)
- USB-C data cable

No other parts are required.

## Software

| Item | Version used |
|---|---|
| Arduino IDE | 2.3.x |
| ESP32 board package (Espressif) | **2.0.17** (newer 3.x/4.x releases break TFT_eSPI) |
| TFT_eSPI | 2.5.43 |
| ArduinoJson | 7.x |
| Weather data | [Open-Meteo](https://open-meteo.com) (no account or API key) |

## Setup

1. Install the ESP32 board package **2.0.17** and select **ESP32 Dev Module**.
2. Install the **TFT_eSPI** and **ArduinoJson** libraries.
3. Replace TFT_eSPI's `User_Setup.h` with the one in this repo. Key settings for this board: `ILI9341_DRIVER`, `USE_HSPI_PORT`, pins 12/13/14/15/2, backlight on pin 21, SPI at 27 MHz.
4. Copy `secrets.example.h` to **`secrets.h`** and fill in your WiFi name, password and coordinates. The ESP32 only supports **2.4 GHz** WiFi.
5. Open the sketch, upload to the board (hold BOOT if it hangs on "Connecting...").

## Security design

This started as a hobby display and was hardened as a learning project.

**Secrets handling**
- WiFi credentials and home coordinates live in `secrets.h`, which is listed in `.gitignore` and never committed. Only a placeholder template (`secrets.example.h`) is in the repo.
- The firmware never prints credentials or request URLs to the serial port.

**Transport security**
- All weather requests use HTTPS.
- Setting `VERIFY_TLS` to `1` makes the device verify the server's certificate against a pinned root CA (`root_ca.h`) instead of accepting any certificate. The clock is synced over NTP first, since certificate checks depend on the date.
- Trade-off: pinning a root CA is strong, but it must be updated if the provider changes certificate authorities.

**Passive scanning only**
- The WiFi screen lists networks the radio can already see. It does not send deauthentication frames, capture handshakes, or attempt to connect to other networks. Only scan networks you own or have permission to assess.

## Threat model

**Assets:** WiFi password, home location, integrity of what the display shows.

| Threat | Impact | Mitigation |
|---|---|---|
| Credentials committed to GitHub | Network compromise | `secrets.h` in `.gitignore`, template file only in repo |
| Rogue access point / man-in-the-middle impersonating the API server | Fake weather data, traffic interception | HTTPS with certificate verification (`VERIFY_TLS`) |
| Someone with physical access reads firmware or serial output | Credential extraction | Credentials never printed; **not mitigated** against flash dumping (no flash encryption) |
| Malicious firmware flashed over USB | Full device compromise | **Not mitigated** (no secure boot); physical access assumed trusted |
| Weak WiFi network at home | Network compromise | Scanner screen flags open, WEP and WPA networks so they can be fixed |

## Known limitations

- No secure boot or flash encryption is enabled.
- The device only trusts the single pinned root CA, so a provider change will require updating `root_ca.h`.
- Weather and scanner data are for display only and are not logged or transmitted anywhere.

## Roadmap

- [ ] NFC screen (PN532) that identifies tag types and notes known weaknesses, using only tags I own
- [ ] TOTP authenticator screen with NTP time sync
- [ ] OTA updates with signature verification

## License

MIT (add a LICENSE file if you publish this).

