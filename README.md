[![CI](https://github.com/piotrborowka/ESP32xSpotify/actions/workflows/ci.yml/badge.svg)](https://github.com/piotrborowka/ESP32xSpotify/actions/workflows/ci.yml)

# ESP32xSpotify Controller with Round TFT display

A small desk controller for Spotify. It has a 360x360 round colour display, a rotary knob, and an ESP32-C3. It shows the track that is playing now, with album art, title, artist and a progress ring. Turn the knob to skip tracks, press it to play or pause, and double-click it to use the knob for volume.

The parts cost **about 10 USD** in total. There is no PSRAM, no SD card and no custom PCB, only three cheap modules and some wires.

> [!NOTE]
> **Credits.** This project was inspired by [cryptooth/Spotify_Controller](https://github.com/cryptooth/Spotify_Controller) and [andrei7c4/espspotifydisplay](https://github.com/andrei7c4/espspotifydisplay). It has since been heavily rebuilt:
> - **Safety.** The OAuth flow, the relay server and the way tokens are stored were redesigned. See [Security design](#security-design).
> - **Cost.** It now runs on very cheap parts (an ESP32-C3 Super Mini, a GC9B72 round TFT and a KY-040 encoder), so the whole build costs about 10 USD.

## Features

- Round "now playing" screen with 140x140 album art, title, artist, elapsed and total time, and a progress arc that keeps moving between polls
- Rotary encoder controls: next and previous track, play/pause, volume, and a settings menu
- Pairing by QR code: scan the code on the screen with your phone and log in to Spotify there. You never type a password on the device.
- Wi-Fi setup through a captive portal hotspot, also opened by scanning a QR code
- Album art is converted to raw RGB565 on the relay server, so the ESP32-C3 never decodes a JPEG and needs no framebuffer
- Only the changed parts of the screen are redrawn, so the firmware fits in the C3's RAM
- A clock screensaver appears when playback is paused; turning or pressing the knob wakes it
- Optional sensors: automatic backlight brightness (ALS-PT19) and room temperature on the playback and clock screens (AHT30)
- Diagnostic screens show Wi-Fi status, NTP status, Spotify API status and latency, and device info
- Adaptive Wi-Fi transmit power: the device starts low to stay cool and raises power only when needed
- An offline **dummy mode** for testing the display and encoder without Wi-Fi or a Spotify account

## Bill of materials

| Part | Notes | Approx. price |
| :--- | :--- | ---: |
| ESP32-C3 Super Mini | Any variant with USB-C | ~2–3 USD |
| 2.1" round TFT, GC9B72, 360x360 | 4-wire SPI, RGB565 | ~5–6 USD |
| KY-040 rotary encoder module | With push button | ~0.5–1 USD |
| ALS-PT19 light sensor breakout | Optional, for auto brightness | varies |
| AHT30 sensor module | Optional, for the temperature readout | varies |
| Dupont wires / hookup wire | | ~0.5 USD |
| **Total** | Without the optional sensors | **≈ 10 USD** |

Prices are typical AliExpress prices and will vary. You also need a USB-C cable, a 5 V USB power supply, and somewhere to run the relay server (see [Relay server](#relay-server)). Any machine that can run Docker will do, such as a home server, a NAS or a small VPS.

## Wiring

| Module | Pin | ESP32-C3 GPIO |
| :--- | :--- | ---: |
| GC9B72 TFT | SCL / SCLK | 4 |
| GC9B72 TFT | SDA / MOSI | 6 |
| GC9B72 TFT | CS | 7 |
| GC9B72 TFT | DC | 5 |
| GC9B72 TFT | RST | 10 |
| GC9B72 TFT | BL (backlight) | 3 |
| GC9B72 TFT | VCC / GND | 3V3 / GND |
| KY-040 | CLK | 0 |
| KY-040 | DT | 1 |
| KY-040 | SW | 20 |
| KY-040 | + / GND | 3V3 / GND |
| ALS-PT19 (optional) | OUT | 2 |
| ALS-PT19 (optional) | + / GND | 3V3 / GND |
| AHT30 (optional) | SDA | 8 |
| AHT30 (optional) | SCL | 9 |
| AHT30 (optional) | VIN / GND | 3V3 / GND |

GPIO 2, 8 and 9 are strapping pins on the ESP32-C3, so use them only for the sensors above. GPIO 21 is free. Notes on the sensors:

- **AHT30:** the module needs pull-up resistors from SDA and SCL to 3V3, which most modules include. They also keep GPIO 8 and 9 high at boot. GPIO 8 drives the onboard LED too, so the LED may blink during readings. Mount the sensor away from the ESP32, the regulator and the display, or it will read too warm. `TEMP_OFFSET_C` corrects a constant error.
- **ALS-PT19:** a bare sensor needs a resistor of about 10 kΩ from OUT to GND, which breakouts usually include. Point it at the room and shield it from the display's own light. The sensor output in full darkness differs between boards, so calibrate it: select Auto, cover the sensor, and set `ALS_OFFSET_MV` to the value in the serial log. `ALS_DARK_MV` and `ALS_BRIGHT_MV` set how far above that offset the minimum and maximum brightness are reached.

The pin numbers and these settings are defined in [newspotify/Globals.h](newspotify/Globals.h).

> [!IMPORTANT]
> The default backlight brightness is **115/255**. That keeps the Super Mini's small 3.3 V regulator inside its thermal limits. Raise it in the menu only if your board and power supply can handle the extra current.

If the knob turns the wrong way, set `ENC_DIR_SIGN` to `1`. For half-step encoders, set `ENC_STEPS_PER_DETENT` to `2`. Both are in [newspotify/Globals.h](newspotify/Globals.h).

## How it works

```
 ┌──────────────┐  pairing / token refresh   ┌──────────────┐   client secret   ┌──────────────┐
 │  ESP32-C3    │ ─────────────────────────▶ │  PHP relay   │ ────────────────▶ │   Spotify    │
 │  controller  │ ◀── RGB565 album art ───── │  (Docker)    │ ◀── JPEG covers ─ │   Accounts   │
 │              │                            └──────────────┘                   │   + CDN      │
 │              │ ── playback state & commands (Bearer access token) ─────────▶ │   Web API    │
 └──────────────┘                                                              └──────────────┘
```

- The **relay** holds the Spotify client secret. It handles the OAuth login, swaps refresh tokens for access tokens, and converts album covers.
- The **device** talks to the Spotify Web API directly to read the playback state (every 3 s) and to send play, pause, next, previous and volume commands. These calls use a short-lived access token.

## Security design

These are the main changes from the projects that inspired this one:

- **The client secret never reaches the device.** Only the relay knows it. The device stores nothing but its own refresh token, in LittleFS.
- **The relay keeps no long-term tokens.** After the OAuth callback, the refresh token is stored once. `poll.php` gives it to the device and deletes it in the same step. Tokens that are never collected are deleted after 10 minutes. `refresh.php` is stateless.
- **Pairing must be confirmed.** `login.php` shows the device ID and asks you to check it against the ID on the controller's screen before you continue to Spotify. A link carrying someone else's device ID therefore can't quietly link your account to their device.
- **Revoked access is handled.** If Spotify returns `invalid_grant`, the device deletes its token and goes back to pairing mode. Rotated refresh tokens are saved automatically.
- **The cover proxy can't be used for SSRF.** `cover.php` accepts only `https://i.scdn.co/image/...` URLs. It does not follow redirects, it uses timeouts, it refuses downloads over 2 MB, and it clamps the output size.
- **The server is locked down.** Only `public/` is served by the web server. `lib/`, `config.php` and the data directory sit outside the web root, and the data directory has mode `0700`. Files are written atomically with mode `0600`. PHP errors and version headers are hidden, URL fopen and file uploads are turned off, and POST bodies are limited to 16 KB.
- **Minimal Spotify scopes.** The device asks only for the permissions needed to read and control playback.

### Known limitations

Please read these before you rely on the device:

- **The firmware does not check TLS certificates.** Every HTTPS call (to the relay and to `api.spotify.com`) uses `setInsecure()`. Traffic is encrypted, but an attacker on your network could intercept it. Pinning the relay's and Spotify's root CAs would fix this.
- **Device IDs come from the chip's MAC address.** They are unique but can be guessed. Pairing confirmation protects the login step. In theory, someone who knows your device ID could still call `poll.php` during the 10-minute window after you authorize, before your device collects the token.
- **The default hotspot password is a placeholder.** Change `WIFI_SETUP_PASSWORD` in [newspotify/Globals.h](newspotify/Globals.h) or pass `-DWIFI_SETUP_PASSWORD=...` as a build flag.

## Setup

### 1. Create a Spotify app

1. Open the [Spotify Developer Dashboard](https://developer.spotify.com/dashboard/) and create an app that uses the **Web API**.
2. Add this redirect URI: `https://your-relay.example.com/callback.php`. Spotify requires HTTPS for redirect URIs that are not on localhost.
3. Note the **Client ID** and **Client Secret**.
4. While the app is in development mode, add your Spotify account under **User Management**.

> Playback control through the Web API needs a **Spotify Premium** account.

### 2. Deploy the relay server

The relay is a PHP 8.2 and Apache Docker image with GD and JPEG support.

```bash
cd backend_php

# Host folders for runtime data and credentials (www-data is uid 33)
sudo mkdir -p /data/spotify-relay/data
sudo chown 33:33 /data/spotify-relay/data && sudo chmod 700 /data/spotify-relay/data

# Credentials
sudo cp config.sample.php /data/spotify-relay/config.php
sudo nano /data/spotify-relay/config.php   # set client ID, secret and redirect URI

docker compose up -d --build
```

The container listens on port **8787**. Put it behind a reverse proxy that handles TLS, such as Caddy, nginx, Traefik or a Cloudflare Tunnel, so that it can be reached at the HTTPS address you registered with Spotify. To change the ports, volumes or time zone, edit [backend_php/docker-compose.yml](backend_php/docker-compose.yml).

| Endpoint | Purpose |
| :--- | :--- |
| `login.php?device_id=…` | Pairing confirmation page, then a redirect to Spotify login |
| `callback.php` | OAuth callback: exchanges the code and saves the refresh token for one hand-off |
| `poll.php?device_id=…` | The device polls this; it returns the token once, then deletes it |
| `refresh.php` (POST) | Exchanges a refresh token for an access token |
| `cover.php?url=…&size=…` | Fetches a Spotify cover, resizes it and returns raw little-endian RGB565 (cached for 30 days) |

### 3. Build and flash the firmware

1. Install [PlatformIO](https://platformio.org/) and open the `newspotify/` folder.
2. Set your relay URL in [newspotify/Globals.cpp](newspotify/Globals.cpp):

   ```cpp
   const char *relay_base_url = "https://your-relay.example.com";
   ```

3. Optionally, set the hotspot password in [newspotify/Globals.h](newspotify/Globals.h) and the time zone in [newspotify/newspotify.ino](newspotify/newspotify.ino). The default time zone is Central European Time:

   ```cpp
   configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org", "time.nist.gov");
   ```

4. Build, upload and open the serial monitor:

   ```bash
   cd newspotify
   pio run -e esp32-c3-devkitm-1 --target upload
   pio device monitor
   ```

| PlatformIO environment | What it builds |
| :--- | :--- |
| `esp32-c3-devkitm-1` (default) | Normal live firmware |
| `esp32-c3-wifi-setup` | Live firmware that always opens the Wi-Fi portal on boot |
| `esp32-c3-dummy` | Offline test build with a fake playlist and generated album art; no Wi-Fi, relay or Spotify needed |

The firmware is about 1.4 MB, which is too big for the default app partition. All environments therefore use the `no_ota.csv` partition table, so OTA updates are not available.

### 4. First boot

1. **Wi-Fi.** On first boot the device starts the `ESP32-Spotify` hotspot. Scan the QR code on the screen, or connect by hand, and enter your Wi-Fi details in the portal. The device then tries to connect at 11, 15 and 19.5 dBm, for 30 s at each level. If all three fail, it reopens the hotspot.
2. **Pairing.** A pairing QR code appears. Scan it, check that the device ID on your phone matches the one shown above the QR code, and log in to Spotify.
3. **Done.** The device collects its token, saves it, reboots, and starts showing whatever is playing on your account.

## Controls

| Where | Action | Result |
| :--- | :--- | :--- |
| Now playing | Rotate | Next / previous track |
| Now playing, volume mode | Rotate | Volume up / down, 5% per step |
| Now playing | Short press | Play / pause |
| Now playing | Double-click | Switch volume mode on / off |
| Anywhere | Long press (0.8 s) | Open / close the settings menu |
| Menu | Rotate / short press | Move between items / select or change a value |
| Clock screensaver | Any input | Wake (the input is not passed on as a command) |
| Wi-Fi connect or pairing screen | Hold 3 s | Clear saved Wi-Fi credentials and restart |

In volume mode, the previous/next icons on the screen change to volume down/up icons. Volume mode stays on until you double-click again. Some Spotify devices don't allow remote volume control; turning the knob does nothing there.

**Menu items:** Brightness (fixed levels or Auto, which needs the ALS-PT19 and never exceeds 115/255), Screensaver (5, 15, 30 or 60 s), TX Power, Info, Wi-Fi / NTP, Spotify API, Reboot, Factory Reset, Exit.

The refresh token, brightness and screensaver timeout are saved to LittleFS. **Factory Reset** asks for confirmation first (Cancel is selected by default), then deletes them together with the saved Wi-Fi credentials and restarts the device. You then set it up again as on [first boot](#4-first-boot).

## Project layout

```
backend_php/             PHP relay (Docker)
├── Dockerfile, docker-compose.yml, php.ini
├── config.sample.php    Spotify credentials template
├── lib/common.php       Shared helpers (outside the web root)
└── public/              The only web-served folder: login, callback, poll, refresh, cover

newspotify/              PlatformIO firmware for the ESP32-C3
├── newspotify.ino       setup() / loop()
├── Globals.*            Pins, relay URL, shared state, defaults
├── ConfigManager.*      Wi-Fi portal, TX power ramp, relay pairing, LittleFS settings
├── SpotifyManager.*     Web API polling, token refresh, commands with retries, dummy mode
├── UIManager.*          Screen state machine and status screens
├── RoundUI.*            GC9B72 drawing, progress arc, RGB565 album art streaming
├── InputManager.cpp     Button debouncing, short, double and long press, menu actions
├── SensorManager.*      Auto brightness (ALS-PT19) and temperature (AHT30)
├── EncoderHandler.*     Interrupt-driven quadrature decoder
└── qrcode.*             QR code generator
```

## Checks

```bash
# Firmware must build without RAM or flash overflow
cd newspotify && pio run

# PHP syntax check
for f in ../backend_php/lib/*.php ../backend_php/public/*.php; do php -l "$f"; done
```

## Disclaimer

This is an unofficial, non-commercial hobby project. It is not affiliated with, endorsed by, or sponsored by Spotify. "Spotify" is a registered trademark of Spotify AB. All other trademarks belong to their respective owners.

## License

Free to use and modify. Please keep the credits to the original projects listed above.

## Support

If you find this project useful and want to say thanks for my work, you can buy me a coffee:

[![Buy me a coffee](https://img.buymeacoffee.com/button-api/?text=Buy%20me%20a%20coffee&emoji=&slug=piotrborow7&button_colour=FFDD00&font_colour=000000&font_family=Poppins&outline_colour=000000&coffee_colour=ffffff)](https://www.buymeacoffee.com/piotrborow7)
