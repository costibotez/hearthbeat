# Home Assistant in a Hearthbeat pilot kit

Pack one Home Assistant Green and its power supply when the order includes the hub. The Seeed MR60BHA2 radar kits join the kit Wi-Fi. The room touchscreen, if supplied, displays their readings independently. Green hosts Home Assistant, its dashboard, and local history. The pilot gateway provides the private Wi-Fi and optional remote connection.

## At the packing bench

1. Plug Green into a **LAN** port on the kit gateway. Reserve the gateway's WAN port for the household router. Pack both Ethernet cables and label their ends **Hub → LAN** and **Home router → WAN**. Put the gateway and Green near the home router where practical. For a wireless home uplink, Green still uses its cable to the kit gateway. [Green setup guide](https://support.nabucasa.com/hc/en-us/articles/24737667232413-Getting-started-with-Home-Assistant-Green)
2. Boot Green with internet access and confirm the onboarding screen appears on a phone connected to the kit Wi-Fi. An existing household hub can be used if it can reach the kit sensors; with this gateway layout the simplest option is connecting it to the kit LAN. The customer's first account owns a new hub.
3. After flashing the kit, run the following with Python 3.11 or later in the ESPHome environment. The check authenticates to each sensor on port 6053, verifies the hardware ID and checks that its presence, pulse, breathing and distance entities exist. It fetches entity descriptions only. Offline sensors, mismatched IDs, missing entities and authentication failures produce a nonzero exit.

   ```sh
   python tools/kit_home_assistant.py verify ".esphome/kits/HB-XXXXXXXX"
   ```
4. Print the generated private **home-assistant.html** pairing card or hand it to the owner as a private file. Each row identifies a room and contains its individual encrypted API key. Keep this sheet inside the box. The public room label carries a sensor ID. The owner card provides the separate secret needed to connect that sensor.
5. On a reference hub with a test owner account, complete the customer steps below and confirm all packed sensors and their four measurement entities appear. Verify the hub and sensors reconnect after restarting them. Use fresh household onboarding for the unit being shipped. Record which steps were physically run in the packing report.

## Customer handoff

Plug in Green, the gateway and sensors. Connect your phone to the kit Wi-Fi and open the Home Assistant app. You can also open `http://homeassistant.local` in your browser. For older installations try `http://homeassistant.local:8123`. Create your owner account and select your home’s time zone. If the hub name does not resolve, open the app's discovered server or use the hub address from the gateway’s client list. [Home Assistant onboarding](https://www.home-assistant.io/getting-started/onboarding/)

In **Settings → Devices & services**, select each discovered ESPHome device. Match the hostname on the owner card, enter its key, and select its room as the area. For a missing discovery, select **Add integration → ESPHome**, enter its card address and port 6053. This is a one-time pairing for each sensor. Moving the complete kit preserves the internal network, the sensor keys and the hub’s saved integrations. [ESPHome integration](https://www.home-assistant.io/integrations/esphome/)

For optional remote access, connect the **gateway** to the customer’s Tailscale account and route the intended local hub address. Use the gateway profile and the packing guide for this step. On a remote phone, enable Tailscale and open the hub's numeric LAN address and installed port. The `.local` address is for the kit network. Test over cellular with Wi-Fi switched off and the packer's computer disconnected.

## Placement card

For presence, pick an unobstructed position facing the intended part of each selected room. Seeed lists a maximum static-presence detection range of 6 m. Mirrors, metal surfaces, running water, moving curtains, vibration and nearby radar units can interfere. Confirm each position in person before fixing the mount.

For breathing and pulse, use the sleep placement. Seeed specifies a location 1 m above the head of the bed, angled 45° downward toward the middle. Keep the actual path to the sleeper's chest within 1.5 m. Use presence mode for seating and desk positions. A floor plan helps identify candidate placements, and a test with the person in their normal position confirms whether the location works. [Seeed MR60BHA2 installation guidance](https://wiki.seeedstudio.com/getting_started_with_mr60bha2_mmwave_kit/#installation-method-and-sensing-range)
