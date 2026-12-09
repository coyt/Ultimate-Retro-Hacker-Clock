# Large VFD Clock · Firmware 2.4

One ESP32-S3 firmware image runs a standalone portrait clock or one position of the six-panel clock. Each panel owns its framebuffer, artwork, settings page, and OTA receiver. The leftmost panel directs the array. Factory defaults are standalone, clock only, 24-hour time, US Eastern with automatic daylight saving.

![Eight digit fonts and built-in frames rendered by the firmware](docs/framebuffer-preview.png)

## Start with one display

1. Open **LargeVFD_V2.code-workspace** in VS Code with PlatformIO and run **VFD: Build firmware**. The project pins pioarduino 55.03.311, Arduino-ESP32 3.3.11, and the ESP32-S3-DevKitC1-N16R8 board definition. The named VFD tasks select a compatible PlatformIO Core (6.1.19 or newer) and can install one under the project's `.pio/host-tools` when necessary. The first build needs Internet access to obtain missing packages.
2. Attach one panel by USB and run **VFD: Install one panel via USB** from **Tasks → Run Task**. With a PlatformIO terminal, the equivalent is `pio run -e usb -t upload`. If several serial devices are attached, append `--upload-port COM7` with the correct port. The Gen 1 source selected in the original project did not start an OTA receiver.
3. Allow five seconds for display warm-up. Join the **VFD-** Wi-Fi network using the setup key shown on that panel and open **http://192.168.4.1/**.
4. Enter your home Wi-Fi SSID and password, leave the role **Standalone**, and save. After connecting, the panel briefly shows its new LAN IP. Open that address from your regular Wi-Fi.
5. Since firmware **2.0.1**, the LAN username is **admin** and the password is the panel's saved **OTA password**. If OTA is disabled, use **admin / admin**. Saving a new **Admin / OTA password** changes both logins immediately. Clearing it restores **admin / admin** and disables Wi-Fi firmware uploads.

Upgrading a 2.0.0 panel via an ordinary USB upload keeps its Wi-Fi settings and OTA password. The old web password is unnecessary for this upload. For access to 2.0.0 before upgrading, use **admin** with the password your phone saved for the panel's **VFD-** Wi-Fi network.

A fresh unit starts its setup AP immediately. With saved credentials it tries the LAN for 15 seconds, then exposes the setup AP and continues trying the LAN every 30 seconds. On reconnection it keeps the AP available for another 30 seconds so the setup browser can see the assigned IP. The same configuration page is available on the LAN at the unit's IP and, on networks supporting mDNS, `http://vfd-<12-digit-mac>.local/`. The setup screen takes priority when the unit loses Wi-Fi.

On this Windows PC the named tasks can use the installed Core 6.2.0 even though the system `pio` command reports 6.1.18. For the same behavior in a terminal, use `python tools/pio_task.py` in place of `pio` in the commands in this guide.

## Assemble HH:MM:SS

Provision the remaining five panels the same way. DHCP reservations on your router keep the manually entered IPv4 addresses stable. The home network must allow communication between its Wi-Fi clients.

| VFD from the left | Role | Shows | Master configuration |
|---|---|---|---|
| 1 | Master | Hours tens | The master's own panel |
| 2 | Slave | Hours ones | First slave IP |
| 3 | Slave | Minutes tens | Second slave IP |
| 4 | Slave | Minutes ones | Third slave IP |
| 5 | Slave | Seconds tens | Fourth slave IP |
| 6 | Slave | Seconds ones | Fifth slave IP |

On panels 2–6 select **Slave**, enter the IP of panel 1, and save. On panel 1 select **Master**, enter the other five addresses in order, and save. Each slave learns its slot from the master. The master page distinguishes a reachable peer from one that has acknowledged saving the current show. Each slave's own page reports its slot, master link, local time, connected SSID, IP, and Internet probe result.

**Time source.** The master always synchronizes with NTP. Select master time to have slaves discipline their local clocks from the master's UTC packets. Select individual NTP to have each slave synchronize directly. Both modes use the same POSIX timezone and daylight-saving rule. While Wi-Fi is up, a slave that loses its master continues from its last saved assignment and running clock. A cold-booted unit awaiting a time source says so on screen.

## Program the six displays

On the master, open **Display program** to change the whole array. Choose from twelve digit fonts. HP 150 Half-Dot is an original rendition of the HP terminal style. A seven-dot-wide, ten-row grid with half-dot horizontal placement gives its curves and diagonals finer steps. [See all ten numerals at panel scale](docs/hp150-preview.png). The 12/24-hour setting changes the displayed hours across the clock. Standalone mode also shows AM or PM in 12-hour mode. Each panel keeps time using the configured timezone.

Check each frame on the digits where it may appear. Standalone mode uses the first matrix column. A digit with Clock enabled displays time between scheduled frames. A digit with Clock disabled goes dark between frames.

| Frame | What the panel draws |
|---|---|
| Clock | The assigned HHMMSS digit, or an analog and digital clock in standalone mode |
| Matrix | Falling character columns |
| WarGames | The Gen 1 WOPR world map in its original landscape orientation, followed by the closing message in portrait |
| Market | Enabled market symbols and their available price history, including indices such as `^GSPC` |
| Game of Life | A locally evolving Conway simulation |
| Immanence | Monochrome generative artwork running in the artist's virtual machine |
| Crypto | Enabled crypto symbols, USD prices and available daily history |
| Weather | Current temperature in °F, humidity, wind in mph, conditions and observation time |
| Breaking news | Readable, stationary BBC U.S. & Canada headlines with the source shown on screen |
| DHARMA | Anubis on the hours-tens panel and the five Swan countdown hieroglyphs on the remaining panels |
| WOPR Command | Six coordinated portrait command screens. Each shows a different scenario with an animated map above and the country names and outcome below |

**Play a frame immediately.** Check its desired digits in the matrix, then select **Hold continuously** next to that frame's timing control. A hold stays active until cleared, including across reboots. Choosing a different hold releases the previous one. Other digits continue their usual schedules. The ordinary countdowns keep advancing during a hold. If you clear it while a scheduled animation still has time left, that animation resumes. If a frame is already due, it can appear immediately. Otherwise the clock or blank frame returns for the remaining wait.

Every demo has its own interval and duration. Choose fixed seconds or a random range. The default interval draws a wait of 180 to 600 seconds. Ordinary demos draw independently on each digit. DHARMA and WOPR Command each draw one wait for the entire array. The first waits start at boot. After a scheduled run, its next wait starts when that run ends. Changing fonts, feeds, holds or matrix selections preserves elapsed time. Editing the interval itself uses the new setting and credits time already elapsed. Global duration limits apply during scheduled playback. The master runs the six schedules when the array is connected.

**Play DHARMA across the clock.** On the master, find the DHARMA row and choose **Select all six**. For an immediate preview, use **Hold continuously** beside DHARMA. Clear the hold for scheduled playback. DHARMA has one interval and one duration for the whole array. Unticking a digit excludes it without shifting the artwork on the other digits. Standalone mode shows a composite of the emblem and the five glyphs.

The master announces a shared cue 250 ms before the artwork should appear. Each participating panel uses its own copy of the graphics and the common playback time. A panel that receives a cue late joins at the current phase. A scheduled cue expires at the common end even if the panel misses the command to resume. Ordinary frame timers keep counting while DHARMA is on screen. [Preview the six-panel artwork](docs/dharma-preview.png)

**Play WOPR Command across the clock.** In the WOPR Command row, use **Select all six**, then **Hold continuously** to start the scene. Clear the hold to return it to the schedule. The original **WarGames** row has its own selection and timing. Upgrading leaves WOPR Command unchecked until you enable it.

The master shuffles a deck of 20 scenarios for each run. Each panel gets a different card at the same time, even if it joins partway through. The upper 128 rows show the animated plot. The lower 128 rows identify the codename, country or countries and outcome. Firmware 2.4.1 uses the country references from the film’s final WOPR strategy scroll, including its U.S./USSR and India/Pakistan pairs. Single-country entries display one country. The codenames and map plates are original artwork. [Film strategy transcription](https://filmjournals.net/wargames_tactics.html). A normal run cycles through a handful of cards. Short durations can end on the first card, and continuous holds repeat the selection. WOPR Command and DHARMA can run at the same time on separate digits. When they need the same digit, the scheduler gives each group a turn. [Watch the six-panel framebuffer preview](docs/wopr-command-preview.gif).

**Set up the feeds.** Enter up to ten symbols under Market and another ten under Crypto. Each row has a lookup symbol and an optional display name of up to 24 printable ASCII characters. For example, use `GC=F` with `GOLD`, or `BTC` with `Bitcoin`. The entered name becomes the heading and the symbol appears below. A blank name keeps the default heading. Renaming a symbol preserves its price history and refresh schedule. Check each symbol to include it in the rotation, then select the corresponding frame in the matrix. Market uses Yahoo Finance symbols such as `^GSPC` and `AVEX`. Crypto uses Kraken USD pairs entered as base symbols such as `BTC`, `ETH` and `XMR`. Each panel fetches data for its enabled frames in the background. Prices carry source timestamps, and graphs use the available daily observations. Readings remain cached in RAM during a temporary service outage.

Weather starts in **Riverview, Florida, USA**. Enter another city with its state and country, or a latitude/longitude pair. The source is Open-Meteo. The news frame uses BBC's U.S. & Canada regional RSS feed. A headline stays still for up to 14 seconds before advancing while the frame is active. Set a longer frame duration or hold it to read several headlines. Feeds refresh roughly every 15 minutes when enabled.

**Upgrading your running clock.** Use the existing six-panel Wi-Fi upload task. Firmware 2.4 reads the 2.0–2.2 Wi-Fi, admin/OTA password, roles, assignments, timing and display program. A digit that had the combined Market frame enabled starts with both Market and Crypto enabled and the same timing for each. The new frames are individually controllable. The old default gallery origin switches to the bundled artwork. A configured custom bridge origin is preserved.

## Immanence gallery

![Fifteen Immanence sketches rendered for the portrait VFD panels](docs/immanence-preview.png)

Fifteen adaptations of the artist's sketches ship with each panel. The ESP32 executes their bytecode locally. The 128 × 240 artwork appears upright with an eight-pixel border at the top and bottom of the 128 × 256 glass. The master sends the selection seed and playback timing. [Sketch list, attribution and rebuild instructions](docs/gallery-api.md)

An explicitly configured gallery bridge can still supply clips. Leave the gallery source empty for bundled sketches.

**Live capture on a PC.** The optional bridge renders a random visible drawing in Chromium and serves the same wire format over your LAN. It keeps a rotating disk cache and can recover from temporary source failures. With Python 3, Node.js, and Chrome or Edge installed, run these commands from the project folder.

```powershell
python -m pip install Pillow
npm install --prefix tools
python tools/gallery_bridge.py
```

Set Gallery source on the master to `http://<PC-LAN-IP>:8787`. Open `http://<PC-LAN-IP>:8787/v1/status` to see the clip count and most recent capture result. The bridge supports `--page` for an individual sketch, `--selector` for an artwork element, and `--grid COLUMNS ROWS` for a page made of one tiled canvas. If needed, use `--chrome` with the local browser executable. Keep the helper running while you want it to supply new clips. On the artist’s homepage the bridge selects a drawing, opens its code view and captures its individual live preview. That selection path was observed on the public site. Automated bridge capture was exercised against a local browser fixture. [Optional clip wire format](docs/gallery-clip-format.md).

**Offline gallery.** Clear Gallery source for local playback. To include your own GIF or animated WebP, run `python tools/gallery_import.py clip.gif` and rebuild. Several filenames create a local playlist. Clear the source or use the imported art as fallback when the live source is unavailable.

## Upload all six over Wi-Fi

1. Set an OTA password on each unit's own settings page. Using the same OTA password lets the uploader prompt once.
2. Copy `fleet.example.json` to `fleet.json`. Replace the six placeholder addresses with your actual panel addresses in HHMMSS order. Each entry can also have a `deviceId` for a permanent hardware identity check and `passwordEnv` for a per-panel password environment variable.
3. Use PlatformIO **Upload** with the default **clock** environment or the task **VFD: Upload six panels over Wi-Fi**. In a PlatformIO terminal the command is `pio run -e clock -t upload`. The uploader reads `VFD_OTA_PASSWORD` or prompts for it in the terminal.

The uploader builds one image, checks six distinct hardware IDs, updates the five slaves, then updates the master. On each panel it checks for a new boot ID **and** the expected image SHA before proceeding. A failed verification stops the rollout and names the panel to check. The USB and OTA environments use the same 16 MB partition table with two application slots. The updater targets the application partition and preserves configuration in NVS.

## Space for additional graphics

Open **Panel memory** on a panel's web page for its running image size, room for firmware growth in the OTA slot, free internal RAM, largest free internal allocation and free PSRAM. Refreshing the page during an animation shows that panel's current usage. The master links to each slave in its peer list.

The N16R8 configuration provides a 6.25 MiB OTA application slot and 8 MiB of installed PSRAM per panel. The six units each store the same image. A packed 128 × 256 monochrome bitmap costs 4 KiB. All 20 WOPR Command maps together cost 21,000 bytes of flash and use the existing display framebuffer.

## Firmware interfaces

| Interface | Purpose |
|---|---|
| HTTP GET `/` | Configuration UI served from firmware flash |
| HTTP GET `/api/status` | Current time, network, scene, gallery state, peer status and per-panel memory |
| HTTP GET / POST `/api/config` | Read sanitized settings or submit a JSON edit. Omitted password fields retain their current values |
| HTTP GET `/api/identity` | Public device ID, firmware version, boot ID and ELF SHA for OTA verification |
| UDP 45260 | Versioned UTF-8 JSON control, config snapshots, acknowledgements, scene and time updates |
| UDP 3232 | ArduinoOTA invitation. The panel then opens a TCP data connection back to the uploader |

The web UI is intended for your private LAN. Its administrator login uses HTTP Digest, and the setup AP is protected by its printed Wi-Fi key. A station-side Internet check expects HTTP 204 from Google's connectivity-check endpoint every minute. **Probe failed** also covers a network that blocks that particular request. Peer control trusts the configured LAN addresses. [Control protocol](docs/cluster.md).

The parallel bus retains the Gen 1 pin mapping and dual-controller display layout. GPIOs 4–11 carry D7–D0. GPIOs 12–15 carry WR, C/D, RD, CS, GPIO 16 controls blanking, and GPIO 3 reads the ambient-light sensor. The 256 × 128 native panel is rotated into a 128 × 256 drawing surface. The build reuses the original display conventions without embedding home network credentials.

## Verification and first hardware check

The six-node host suite exercises settings migration, packet loss, persistence, mixed-version updates and flash write recovery. On Linux with g++, pkg-config and libcjson-dev, run `python3 tests/cluster/run.py` from the project root.

For a quick visual check after updating, open the master page. Select Weather on a single digit and check **Hold continuously** beside Weather. Confirm its location and the behavior of the other five digits. Clear the hold to return to normal playback. For the gallery, repeat with Immanence. Switching the clock format at noon or midnight also illustrates how the hour digits change between 12-hour and 24-hour display.

## Artwork and licensing

The generative art demo runs 15 sketches by MoonFingerRF across the VFD panels. Explore her [Immanence gallery](https://immanencepure.xyz/) and the [upstream sketch runtime](https://github.com/MoonFingerRF/immanence-sketches).

Coyt Barringer's original firmware, documentation, and hardware design contributions are available under the [MIT license](LICENSE). See [third-party notices](THIRD_PARTY_NOTICES.md) for the Immanence runtime, font data, and component libraries embedded in the hardware files.
