# Apartment network

The touchscreen ESP32 is the room hub and the Tailscale endpoint. It polls the individual sensor dashboards over Wi-Fi and serves the room cards over the tailnet. Each radar continues running its own measurements, settings, dashboard and encrypted ESPHome API.

| Role | Path |
| --- | --- |
| Bedroom | Direct Wi-Fi when associated. When disconnected, it tries Bathroom, Room 2 and Kitchen in that order. |
| Bathroom, Room 2 and Kitchen | Continue reporting their own rooms over Wi-Fi. Each can also forward bedroom readings while its Wi-Fi is connected. |
| Touchscreen | Shows separate room presence, pulse, breathing, distance and last check-in. The bedroom detail shows the active relay when one is in use. |

The bedroom probes the configured station MAC addresses every five seconds and sends a sample to the first responding relay in priority order. A missing acknowledgment advances it to the next responding relay. The panel queries the relay caches over the Wi-Fi LAN and uses the freshest sample whenever direct bedroom polling is unavailable. The ESP-NOW and LAN messages use AES-256-CCM with fresh challenges and authenticated source and destination addresses. A relayed sample expires after 20 seconds. An expired sample clears bedroom readings and the panel shows its existing offline state. A radar that has yet to produce a valid presence reading shows as unavailable while its connection path is visible.

The radar packages target the ESP32-C6 and the touchscreen package targets the ESP32-2432S028R. The example uses the first monitor slot for the Room 2 backup relay, the second for Bedroom, the third for Bathroom and the fourth for Kitchen. Match those slots to the physical sensors in your local profile. The panel keeps its configured room labels.

## Back up and prepare

1. Save the exact installed app image, settings and recovery information for each board before updating it. Keep a private flash readback when USB is available. Flash dumps and apartment-specific builds contain credentials. Keep a copy of the active monitor YAML and the native Tailscale component checkout.
2. Verify each device's **station** MAC. Use the station address from the router or the ESP32-C6 USB readout. The shorter hostname suffix alone does not give the full MAC. Use the router's fixed 2.4 GHz channel for the bedroom recovery hotspot and the participating relay APs. The panel and relays must share a LAN with client-to-client UDP broadcast allowed on port 42152.
3. Populate the apartment entries shown in [secrets.example.yaml](../secrets.example.yaml) in the ignored secrets.yaml. Create a random bridge key with `openssl rand -hex 32`. If no private HTTPS update server is configured, keep the example .invalid manifest addresses and use native OTA or USB.
4. Copy the apartment examples to separate local hearthbeat-*.yaml files at the repository root. For the touchscreen, point its panel package at the currently installed YAML, including the native Tailscale layer. The monitor package defaults to the existing second slot for the bedroom. If the panel uses another slot, set hearthbeat_room_monitor.relay_host to that bedroom host. Set unique, space-free build paths for each profile.

## Install and test one device at a time

1. Compare the panel's existing room readings on its screen and at /rooms over Tailscale. Record which room tiles are reachable.
2. Update Bathroom using its current dashboard's software upload or USB. Confirm its own radar, saved settings and dashboard still work. Apply the same relay build to Room 2 and Kitchen separately and check each room before moving on.
3. Install the bedroom build over USB or through its existing recovery hotspot. Near the router, check that the direct Wi-Fi and local dashboard readings match the previous build.
4. Install the panel build while USB recovery is available. Verify the four room cards, readings, touch gestures, saved names and language, and remote /rooms access over Tailscale. For the panel use its own firmware and its existing password-protected OTA endpoint.
5. Return the sensor to the bedroom and confirm **ESP-NOW via Bathroom** appears on the panel. Turn off Bathroom. Verify the bedroom switches to the next reachable relay. Restore Bathroom and check that it becomes the preferred relay again. Power off the bedroom and wait 20 seconds plus the dashboard refresh period. Its last sample must expire while the other room tiles continue updating.
6. Restore the bedroom's direct Wi-Fi and check that the panel switches back to it. Then test the password-protected bedroom hotspot and captive portal at [192.168.4.1](http://192.168.4.1/). The recovery portal starts after 30 seconds without Wi-Fi when credentials are already saved. It can change Wi-Fi credentials or install a matching OTA app image. USB is the fallback if the portal is unavailable.

If a check fails, restore the saved app image or flash backup for that board and verify the previous behavior before continuing.

## Firmware updates

- **Touchscreen.** Upload the panel app over its existing ESPHome OTA endpoint on the Tailscale address. Keep the Tailscale package and the same panel identity in the build.
- **Wi-Fi radars.** The apartment build adds password-authenticated native OTA. Use `esphome upload <local-profile>.yaml --device <sensor-IP>` from the LAN. For off-site maintenance, run it on a trusted LAN machine reached over Tailscale, or reach the sensors through a supported Tailscale subnet router. The touchscreen's Tailscale enrollment reaches the touchscreen's own services. The currently installed ESP32 client lacks subnet routing.
- **Dashboard updates.** Provide separate private HTTPS manifests for the bedroom and shared relay builds if using the existing dashboard updater. Give each new release a higher version and publish only to the matching manifest. Keep the binaries private because they contain apartment credentials.
- **Bedroom on ESP-NOW only.** The relay forwards telemetry. ESPHome OTA requires an IP connection. Use the captive recovery hotspot or USB for the bedroom unless you can restore its direct Wi-Fi. Espressif provides an ESP-NOW OTA SDK. A future relay-assisted updater would need board-specific images, signature verification, interrupted-transfer recovery, and a tested rollback before it can safely replace the current app. [Espressif ESP-NOW OTA API](https://docs.espressif.com/projects/esp-now/en/latest/esp32/api-reference/ota/espnow_ota.html)

References for radio channel behavior and recovery are available in the vendor documentation. [ESP-NOW for ESP32-C6](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c6/api-reference/network/esp_now.html), [ESPHome captive portal](https://esphome.io/components/captive_portal/), [ESPHome OTA](https://esphome.io/components/ota/esphome/)

## Diagnostics, alerts and history

Open **Diagnostics** in the panel’s browser dashboard. On the touchscreen, open a room and tap **Diagnostics** or its relay name at the bottom left. The browser shows the last panel check-in, radar freshness, relay heartbeat and Wi-Fi signal where available. Relay health also shows whether each relay has a fresh Bedroom sample, which helps distinguish a broken Bedroom-to-relay link from a broken relay-to-panel link. The last 16 connection transitions are kept in memory.

The apartment extension records occupancy and outages locally in five-minute buckets for the last 24 hours. An hour can contain both occupancy and an outage. The chart and table show approximate observed minutes. The history is saved hourly once the panel has a clock, so a restart can lose the current unsaved hour. If network time is unavailable, the signed-in Diagnostics screen offers **Use this device’s clock** for history and diagnostics. That fallback lasts until the panel restarts or obtains network time. Pulse and breathing are off by default. To collect them, set `hearthbeat_room_monitor.vital_history: true` in the local panel profile.

Add `apartment/monitor-alerts.yaml` to the panel packages to enable the existing Telegram sender. It reads `telegram_bot_token` and `telegram_chat_id` from the local secrets file. The panel queues an outage after two continuous minutes and a recovery after that outage. Brief relay switches are recorded without a message. Telegram delivery requires the panel and internet connection to be online. Review the chat destination before enabling the package.

Diagnostics reports the installed build and the time when the panel first confirmed a later build. Entries with only the initial baseline have no change timestamp. Direct monitoring works with the previous radar firmware. Exact relayed radar age, Bedroom build information over ESP-NOW, and independent relay heartbeat and signal reporting require the upgraded radar firmware. Update the panel first, then each relay and the bedroom. Readings continue using the existing packet format while the extra metadata is added.

### Verify an update and its rollback image

Store the original app and its SHA-256 with the backup of the board’s configuration. Compute and record the new app checksum when building or receiving it from your trusted release source. Before uploading, verify both files and their chip targets.

```sh
python3 tools/apartment_firmware.py touchscreen new.ota.bin NEW_SHA256 previous.ota.bin PREVIOUS_SHA256
```

Use the `radar` target for ESP32-C6 boards. Use the actual matching role build for Bedroom or a relay. Firmware verification checks the bytes, chip target and OTA size. After an update, confirm that the board reports its expected build and produces a fresh reading before updating another board. To rehearse rollback, use a test board or a maintenance window, upload the saved app through native OTA or USB, and confirm the old build and room readings. Use the full flash backup for USB recovery if the normal app and OTA endpoint are unreachable.
