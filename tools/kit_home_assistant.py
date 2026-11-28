"""Generate the household's private Home Assistant pairing card at the packing bench."""

from base64 import b64decode
from html import escape
import os
from pathlib import Path


def write_handoff(kit_dir: Path, rooms: list[dict]) -> None:
    """Write a local, self-contained page with the key of each packed sensor."""
    cards = []
    for room in rooms:
        key = room["api_key"]
        if len(b64decode(key, validate=True)) != 32:
            raise ValueError("A sensor is missing a valid Home Assistant key")
        name = escape(room["name"])
        host = escape(room["host"], quote=True)
        cards.append(f"""
        <section><h2>{name}</h2><label>Sensor address
        <input readonly spellcheck="false" value="{host}"></label>
        <label>Encryption key<input class="key" readonly spellcheck="false"
        value="{escape(key, quote=True)}"></label><button type="button">Copy key</button>
        <span role="status"></span></section>""")

    html = """<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="referrer" content="no-referrer"><title>Connect your rooms · Hearthbeat</title>
<style>
*{box-sizing:border-box}body{margin:3rem auto;padding:0 1.2rem;max-width:48rem;font:1rem/1.5 -apple-system,BlinkMacSystemFont,"Segoe UI",sans-serif;color:#192a29;background:#f4f8f7}
h1{line-height:1.1;font-size:clamp(2rem,5vw,3rem);margin:.35rem 0 1rem}h2{font-size:1.25rem;margin:0 0 .65rem}
section{break-inside:avoid;border:1px solid #c7d5d0;border-radius:1rem;background:white;margin:1rem 0;padding:1rem}
label{display:block;margin-bottom:.65rem}input{display:block;width:100%;font:1rem ui-monospace,monospace;border:0;background:#f5f8f7;padding:.45rem}
button{font:inherit;background:#075f51;color:white;border:0;border-radius:.6rem;padding:.45rem .8rem}
a{color:#075f51}footer{margin:1.5rem 0;font-size:.9rem}section span{margin-left:.4rem}
@media print{body{background:white;margin:0;max-width:none;font-size:.85rem}button,section span{display:none}section{margin:.5rem 0;padding:.5rem}input{font-size:.85rem}a{color:inherit}}
</style><main><strong>Hearthbeat</strong><h1>Connect your rooms to Home Assistant</h1>
<p>Keep this card with your household. Each key gives access to one room sensor.</p>
<ol><li>Connect the Home Assistant hub by Ethernet to a LAN port on your Hearthbeat gateway.
Power the gateway, hub and room sensors. Join the kit Wi-Fi on your phone.</li>
<li>Open the Home Assistant app or <a href="http://homeassistant.local">open your hub</a>.
If it uses port 8123, <a href="http://homeassistant.local:8123">open this address</a>.
On a new hub, follow the prompts to create your household owner account.</li>
<li>In <strong>Settings → Devices &amp; services</strong>, choose a discovered ESPHome sensor,
match its address below, and enter its encryption key. Repeat for each room.
If a sensor is missing, choose <strong>Add integration → ESPHome</strong>, enter the sensor address and use port 6053.</li>
</ol>""" + "".join(cards) + """
<footer>When pairing is complete, the sensors reconnect to this hub automatically on the kit network.</footer>
</main><script>
for(const button of document.querySelectorAll('section button')){
  button.onclick=async()=>{
    const section=button.closest('section'),input=section.querySelector('.key'),status=section.querySelector('[role=status]');
    try{await navigator.clipboard.writeText(input.value);status.textContent='Copied.'}
    catch{input.focus();input.select();status.textContent='Key selected. Use Copy.'}
  };
}
</script></html>"""
    path = Path(kit_dir) / "home-assistant.html"
    with open(path, "x", encoding="utf-8", opener=lambda p, flags: os.open(p, flags, 0o600)) as output:
        output.write(html)


async def verify_rooms(kit_dir, rooms, api_client):
    """Check identity and required entities through the same encrypted API as HA."""
    import asyncio

    import yaml

    passed = True
    required = {"Presence", "Heart rate", "Breathing rate", "Distance"}
    for slot, room in enumerate(rooms, 1):
        path = kit_dir / f"sensor-{slot}" / "secrets.yaml"
        credentials = yaml.safe_load(path.read_text(encoding="utf-8"))
        host = room["host"]
        key = credentials["api_encryption_key"]
        if len(b64decode(key, validate=True)) != 32:
            raise ValueError(f"Invalid key for sensor {slot}")
        client = api_client(host, 6053, noise_psk=key, client_info="Hearthbeat packing station",
                            expected_name=host.removesuffix(".local"), provide_time=False)
        try:
            async with asyncio.timeout(20):
                await client.connect(login=True, log_errors=False)
                info, entities, _ = await client.device_info_and_list_entities()
                mac_tail = info.mac_address.replace(":", "").lower()[-6:]
                missing = required - {entity.name for entity in entities}
                if mac_tail != room["id"].lower()[-6:]:
                    result = "Different sensor plugged in"
                elif missing:
                    result = "Missing entities: " + ", ".join(sorted(missing))
                else:
                    result = "OK"
        except Exception as error:
            result = f"Connection check failed ({type(error).__name__})"
        finally:
            await client.disconnect(force=True)
        print(f"{room['name']} ({host}) — {result}")
        passed = passed and result == "OK"
    return passed


if __name__ == "__main__":
    import argparse
    import asyncio
    import json
    import sys

    parser = argparse.ArgumentParser(description="Check a packed kit's encrypted Home Assistant sensor connections")
    parser.add_argument("action", choices=["verify"])
    parser.add_argument("kit_dir", type=Path)
    args = parser.parse_args()
    try:
        from aioesphomeapi import APIClient

        manifest = json.loads((args.kit_dir / "kit.json").read_text(encoding="utf-8"))
        if not 1 <= len(manifest["rooms"]) <= 4:
            parser.error("kit.json must contain one to four rooms")
        ok = asyncio.run(verify_rooms(args.kit_dir, manifest["rooms"], APIClient))
    except ImportError:
        parser.exit(2, "Use the Python 3.11+ environment where ESPHome is installed.\n")
    except (KeyError, ValueError, OSError) as error:
        parser.exit(2, f"Could not read the private kit files ({type(error).__name__}).\n")
    sys.exit(0 if ok else 1)
