# Pack a Hearthbeat pilot kit

## From floor plan to packing file

The home planner accepts a floor plan image, its full width in metres, and one to four rooms. Mark a furniture target, possible mounting spots and any obstacles between them. The review selects a candidate for each room and requests one radar per room. After submission the customer can print the annotated plan or save it as a PDF from their browser. The server keeps the request, contact email and placement coordinates. The original floor plan stays in the browser. A pilot request starts a conversation about price and delivery.

As the operator, sign into the planner’s packing bench at `/packing`. Paste your warehouse key from the private file `.esphome/pilot-operator/packing-token` on the packing Mac. Open a request to see the contact email and download its packing file. Store the file privately. The bench lists the latest 100 requests. The customer's confirmation JSON also works as packing input. On another deployment, configure the server-side secret `HB_PACKING_TOKEN` to enable operator access.

## Prepare the hardware

For the pilot, pack one Home Assistant Green, one private Wi-Fi gateway, one ESP32-2432S028R touchscreen with ST7789 display, and the requested number of Seeed MR60BHA2 radar kits with XIAO ESP32-C6. Include power supplies, appropriate USB cables, sensor mounts and two Ethernet cables. One cable runs from the home router to the gateway WAN port, the other from the gateway LAN port to Green. The firmware here targets the complete Seeed C6 radar kit. [Sensor hardware and placement](https://wiki.seeedstudio.com/getting_started_with_mr60bha2_mmwave_kit/)

1. On the Mac or Linux packing station, activate the ESPHome environment. The pilot build was checked with ESPHome 2026.6.5. Install the packing dependencies and create the kit from the downloaded file. Set the destination household's IANA time zone. The example below uses Romania.

   ```sh
   python -m pip install -r tools/packing-requirements.txt
   python tools/kit_pack.py create ~/Downloads/HB-XXXXXXXX.json --timezone Europe/Bucharest
   ```

2. When prompted for each room, scan the sensor's Wi-Fi station MAC or enter the last six hexadecimal characters. Keep the devices in that order. The tool reserves the IDs, creates a private directory under `.esphome/kits/` and generates credentials and room labels. Back up that directory privately. To reprint or resume, reopen the saved kit directory.

3. On a dedicated kit gateway such as a GL.iNet Beryl AX, enter the settings from the generated `gateway-private.json` in the router admin panel. Set the administrator password, LAN address and /24 mask, then reconnect at its new LAN address. Apply the DHCP range, 2.4 GHz SSID and WPA2 AES password. Use router mode with client isolation off so the devices can discover one another. Set Ethernet WAN to DHCP. For a wireless home uplink, join the customer's network through the gateway's repeater settings. Check that the upstream and kit subnets do not overlap.

4. From the project directory, set `kit` to the generated folder. Plug in one assigned board at a time, using the serial device path for that board. Repeat the sensor command with each numbered subdirectory. Run the monitor command with the touchscreen connected.

   ```sh
   kit=".esphome/kits/HB-XXXXXXXX"
   esphome run "$kit/sensor-1/sensor.yaml" --device <serial-port>
   esphome run "$kit/monitor.yaml" --device <serial-port>
   ```

   Replace the entire `<serial-port>` placeholder with the actual device path. After a successful flash, exit the log viewer. Print **setup-and-labels.html**, apply the matching sensor and box labels, and place the setup card and **home-assistant.html** pairing card inside the box. The setup card includes private network credentials.

## Verify a physical kit

Join the kit Wi-Fi and power every device. Allow the touchscreen to complete a polling cycle. Run both checks with the actual kit ID.

```sh
python tools/kit_pack.py check HB-XXXXXXXX
python tools/kit_home_assistant.py verify ".esphome/kits/HB-XXXXXXXX"
```

Match the room shown on screen to the sensor you unplug. Restore power and confirm it returns online in that room. Open a room and return using both the button and the swipe gesture. Test each sensor in its planned position. For a bed, confirm the sensor has a clear path to a resting person's chest and can acquire breathing, pulse and distance. For a presence room, check occupied and empty transitions. On a reference Green, verify discovery and reconnection using the [Home Assistant handoff](pilot-home-assistant.md).

Test portability by moving the whole kit to a second upstream network. The touchscreen should find its labeled sensors after a cold start. With only the WAN disconnected, check that the local room dashboard still updates. Record the result for each room before packing.

## Optional remote access

The customer signs the gateway into their own Tailscale account under **Applications → Tailscale**. Enable **Advertise LAN Subnets** (called **Allow Remote Access LAN** on earlier firmware), approve the kit LAN route in the Tailscale admin console, and allow the intended household devices to reach the monitor and Green. Reserve Green's LAN address in DHCP and record its working URL on the owner card. Keep the WAN-subnet and exit-node options off for this setup. GL.iNet documents supported models and marks this integration as beta. [Router setup guide](https://docs.gl-inet.com/router/en/4/interface_guide/tailscale/)

With the Mac disconnected, use a phone on cellular with Tailscale enabled. Open the numeric monitor URL from the setup card and the numeric Green URL. The powered gateway needs an internet uplink for remote access. When the customer moves, reconnect that one uplink. The sensors continue to use the kit SSID.
