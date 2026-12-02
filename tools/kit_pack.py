#!/usr/bin/env python3
"""Prepare and verify the hardware for one Hearthbeat pilot order."""
import argparse
import base64
import fcntl
from html import escape
from io import BytesIO
import ipaddress
import json
import os
from pathlib import Path
import re
import secrets
import shutil
import sys
import tempfile
import urllib.error
import urllib.request
from zoneinfo import ZoneInfo, ZoneInfoNotFoundError

import segno
import yaml
from kit_home_assistant import write_handoff

ROOT = Path(__file__).resolve().parents[1]
STORE = ROOT / ".esphome/kits"
ORDER_ID = re.compile(r"HB-[A-F0-9]{8}")
ORDER_SCHEMA = "hearthbeat.order.v1"


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))


def write_json(path, data):
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n")


def chip_id(value):
    value = value.strip().lower().removeprefix("hearthbeat-")
    if re.fullmatch(r"(?:[0-9a-f]{2}:){5}[0-9a-f]{2}", value):
        value = value.replace(":", "")
    if not re.fullmatch(r"[0-9a-f]{6}|[0-9a-f]{12}", value):
        raise ValueError("Scan the six-character sensor ID or the board's Wi-Fi station MAC.")
    return value[-6:]


def room_names(order):
    if not isinstance(order, dict) or order.get("schema") != ORDER_SCHEMA or not ORDER_ID.fullmatch(str(order.get("orderId", ""))):
        raise ValueError("Expected a Hearthbeat order with an HB-XXXXXXXX order ID.")
    records = order.get("rooms")
    if not isinstance(records, list) or not 1 <= len(records) <= 4:
        raise ValueError("The pilot supports one to four rooms.")
    names = []
    for record in records:
        name = record.get("name") if isinstance(record, dict) else None
        if not isinstance(name, str) or not 1 <= len(name.strip()) <= 32 or not all(
            c.isalnum() or c in " -'’.,()&" for c in name
        ):
            raise ValueError("Use room names up to 32 characters with letters, numbers and ordinary punctuation.")
        names.append(name.strip())
    if len(set(n.casefold() for n in names)) != len(names):
        raise ValueError("Each room label needs a distinct name.")
    return names


def qr(value):
    stream = BytesIO()
    segno.make_qr(value, error="m").save(stream, kind="svg", scale=3, border=4, xmldecl=False, svgversion=None)
    return stream.getvalue().decode()


def customer_sheet(folder, kit, rooms, wifi_password, dashboard_password, admin_password):
    kit_id = kit["id"]
    ssid = kit["ssid"]
    dashboard = "http://" + kit["monitor"] + "/rooms"
    logo = (ROOT / "docs/images/logo.svg").read_text()
    labels = []
    for number, room in enumerate(rooms, 1):
        name = escape(room["name"])
        code = room["id"].upper()
        for purpose in ("Sensor", "Box compartment"):
            labels.append(f'<article><div><small>{purpose} · {kit_id}</small><h2>{number}. {name}</h2><code>{code}</code></div>{qr(code)}</article>')
    notes = []
    for room in rooms:
        guide = ("Mount at the bed head, 1 m above the bed, tilted down 45° toward the chest. "
                 "Measure a chest distance of 1.5 m or less." if room["mode"] == "sleep" else
                 "Aim toward the planned area with a clear sight line. Test stationary presence within 6 m.")
        placement = room.get("placement")
        planned = f" Estimated distance on your plan: {placement['distanceMeters']:.1f} m." if placement else ""
        notes.append(f"<li><b>{escape(room['name'])}</b> · {escape(room['furniture'])}. {guide}{planned}</li>")
    page = f"""<!doctype html><html lang="en"><meta charset="utf-8"><title>{kit_id} · Hearthbeat setup</title>
<style>*{{box-sizing:border-box}}body{{font:16px/1.45 system-ui;color:#192d31;max-width:760px;margin:2rem auto;padding:1rem}}
header{{display:flex;align-items:center;gap:12px}}header svg{{width:38px;height:38px}}small{{color:#485e62}}h1{{font-size:2rem}}h2{{font-size:1.16rem}}main{{display:grid;grid-template-columns:1fr 1fr;gap:14px}}section{{border:1px solid #b6ccc6;border-radius:12px;padding:14px}}section svg{{display:block;width:30mm;height:30mm}}.labels{{display:grid;grid-template-columns:1fr 1fr;gap:4mm}}
article{{display:flex;align-items:center;justify-content:space-between;border:1px dashed #697b7c;padding:3mm;break-inside:avoid}}article svg{{width:18mm;height:18mm;flex-shrink:0}}h2{{overflow-wrap:anywhere}}code{{overflow-wrap:anywhere}}@media print{{body{{margin:0;max-width:none}}.stickers{{break-before:page}}}}@media(max-width:500px){{main,.labels{{grid-template-columns:1fr}}}}</style>
<header>{logo}<strong>Hearthbeat</strong><small>{kit_id}</small></header><h1>Set up your home</h1>
<ol><li>Connect the gateway's WAN port to your home router with the supplied Ethernet cable. Plug the gateway into power.</li>
<li>Connect Home Assistant Green to a LAN port on the gateway and power it. Use the enclosed Home Assistant pairing card.</li>
<li>Power the touchscreen. Place each sensor in the room on its label, following the placement plan. Plug in the sensors.</li>
<li>On the touchscreen, check that all {len(rooms)} rooms are online. Tap a room for its readings. If a sensor is offline, check its power and try it beside the gateway.</li></ol>
<main><section><h2>Join kit Wi-Fi</h2>{qr('WIFI:T:WPA;S:'+ssid+';P:'+wifi_password+';;')}<p>{ssid}<br><code>{wifi_password}</code></p></section>
<section><h2>Open your rooms</h2>{qr(dashboard)}<p><a href="{dashboard}">{dashboard}</a><br>Username <b>owner</b><br>Password <code>{dashboard_password}</code></p></section></main>
<h2>Your placement notes</h2><ol>{''.join(notes)}</ol><p>Keep this card with your household. If you move, reconnect the gateway at your new home. Room labels stay with their sensors.</p>
<h2>Gateway settings</h2><p>While connected to kit Wi-Fi, open <b>http://{kit['gateway']}</b> to change the home uplink or connect the gateway to your Tailscale account. Gateway administrator password <code>{escape(admin_password)}</code>.</p>
<div class="stickers"><h1>Room labels</h1><div class="labels">{''.join(labels)}</div></div></html>"""
    (folder / "setup-and-labels.html").write_text(page, encoding="utf-8")


def provision(folder, kit_id, names, ids, timezone, records):
    serial = int(kit_id[3:], 16)
    subnet = f"10.{128 + (serial >> 8) % 64}.{serial % 256}"
    rooms = [dict(name=name, id=chip, host=f"hearthbeat-{chip}.local") for name, chip in zip(names, ids)]
    for room, record in zip(rooms, records):
        if record.get("mode") not in ("sleep", "presence"):
            raise ValueError("Room mode must be sleep or presence.")
        room["mode"] = record["mode"]
        room["furniture"] = str(record.get("furniture", ""))[:40]
        if all(k in record for k in ("mount", "target", "distanceMeters")):
            distance = record["distanceMeters"]
            if not isinstance(distance, (int, float)) or not 0 < distance <= 6:
                raise ValueError("Invalid recommended distance in the packing file.")
            room["placement"] = {k: record[k] for k in ("mount", "target", "distanceMeters")}
    kit = dict(id=kit_id, ssid="Hearthbeat-" + kit_id[3:], gateway=subnet+".1",
               monitor=subnet+".20", dhcp=[subnet+".100", subnet+".249"], rooms=rooms)
    wifi_password = secrets.token_hex(10)
    dashboard_password = secrets.token_urlsafe(15)
    admin_password = secrets.token_urlsafe(20)
    write_json(folder / "kit.json", kit)
    write_json(folder / "gateway-private.json", {
        "lan": kit["gateway"] + "/24", "dhcp": kit["dhcp"], "ssid_2ghz": kit["ssid"],
        "wifi_security": "WPA2-Personal (AES)", "wifi_password": wifi_password,
        "gateway_admin_password": admin_password,
        "uplink": "Ethernet WAN (DHCP) or Wi-Fi repeater in router mode", "client_isolation": False})
    # Freeze only the shared firmware inputs. Personal configurations never enter a kit.
    for filename in ("hearthbeat-base.yaml", "hearthbeat-personal.yaml", "hearthbeat_discovery.h", "room-monitor-hardware.yaml"):
        shutil.copyfile(ROOT / filename, folder / filename)
    for subdir in ("www", "components/hearthbeat_room_monitor", "docs/images"):
        target = folder / subdir
        target.mkdir(parents=True)
        for source in (ROOT / subdir).iterdir():
            if source.is_file() and (subdir != "docs/images" or source.name in ("logo.png", "logo.svg")):
                shutil.copyfile(source, target / source.name)
    # Keep build paths outside source directories containing spaces.
    build_base = Path(tempfile.gettempdir()).resolve() / f"hearthbeat-build-{os.getuid()}"
    build_base.mkdir(mode=0o700, exist_ok=True)
    if build_base.is_symlink() or build_base.stat().st_uid != os.getuid() or build_base.stat().st_mode & 0o077:
        raise ValueError(f"Build cache must be a private directory owned by this user: {build_base}")
    if " " in str(build_base):
        raise ValueError("Set TMPDIR to a private build directory without spaces.")
    build = str(build_base / kit_id)
    credentials = dict(wifi_ssid=kit["ssid"], wifi_password=wifi_password, web_username="owner",
                       web_password=dashboard_password, ota_password=secrets.token_urlsafe(24))
    handoff = []
    for number, room in enumerate(rooms, 1):
        key = base64.b64encode(secrets.token_bytes(32)).decode()
        handoff.append(dict(name=room["name"], host=room["host"], api_key=key))
        # Individual ESPHome secret files keep HA keys and OTA passwords distinct.
        node = folder / f"sensor-{number}"
        node.mkdir()
        shutil.copyfile(folder / "hearthbeat_discovery.h", node / "hearthbeat_discovery.h")
        shutil.copytree(folder / "www", node / "www")
        shutil.copyfile(folder / "hearthbeat-personal.yaml", node / "hearthbeat-personal.yaml")
        (node / "secrets.yaml").write_text(yaml.safe_dump(dict(credentials, api_encryption_key=key,
            ap_password=secrets.token_urlsafe(14), ota_password=secrets.token_urlsafe(24))))
        name = room["host"].split(".")[0]
        config = "substitutions:\n" + "".join(f"  {k}: {json.dumps(v,ensure_ascii=False)}\n" for k,v in {
            "name": name,"room":room["name"],"timezone":timezone,"build_dir":build}.items())
        config += f"""packages:
  base: !include ../hearthbeat-base.yaml
  personal: !include hearthbeat-personal.yaml
wifi:
  ap:
    ssid: "HB-{room['id']} Setup"
text_sensor:
  - platform: template
    name: Packing sensor ID
    lambda: return get_mac_address().substr(6);
    update_interval: 10s
"""
        (node / "sensor.yaml").write_text(config)
    (folder / "secrets.yaml").write_text(yaml.safe_dump(credentials))
    monitor = f"""packages:
  display: !include room-monitor-hardware.yaml
substitutions:
  monitor_build_dir: {json.dumps(build + '/monitor')}
esphome:
  name: hb-{kit_id[3:].lower()}-monitor
wifi:
  manual_ip:
    static_ip: {kit['monitor']}
    gateway: {kit['gateway']}
    subnet: 255.255.255.0
    dns1: {kit['gateway']}
hearthbeat_room_monitor:
  kit_id: {kit_id}
  rooms: {json.dumps([{"name": room["name"], "host": room["host"], "mode": room["mode"]} for room in rooms],ensure_ascii=False)}
"""
    (folder / "monitor.yaml").write_text(monitor)
    write_handoff(folder, handoff)
    customer_sheet(folder, kit, rooms, wifi_password, dashboard_password, admin_password)


def create(args):
    order=read_json(args.order)
    names=room_names(order)
    kit_id=order["orderId"]
    ZoneInfo(args.timezone)
    ids=args.sensor_id or [input(f"Scan the Wi-Fi MAC or six-character sensor ID for {n}: ") for n in names]
    ids=[chip_id(value) for value in ids]
    if len(ids)!=len(names) or len(set(ids))!=len(ids):
        raise ValueError("Scan exactly one distinct sensor per planned room, in order.")
    store=args.store.resolve()
    store.mkdir(mode=0o700,parents=True,exist_ok=True)
    if store.stat().st_mode & 0o077:
        raise ValueError("Choose a private packing directory (permissions 0700).")
    with (store / ".packing.lock").open("a") as lock:
        fcntl.flock(lock,fcntl.LOCK_EX)
        target=store / kit_id
        if target.exists():
            raise ValueError(f"{kit_id} already exists. Reprint the saved labels or resume flashing from that directory.")
        for other in store.glob("HB-*/kit.json"):
            used={r["id"] for r in read_json(other)["rooms"]}
            if used.intersection(ids):
                raise ValueError(f"A scanned sensor already belongs to {other.parent.name}.")
        with tempfile.TemporaryDirectory(prefix=".packing-",dir=store) as temp:
            stage=Path(temp)/kit_id
            stage.mkdir()
            provision(stage,kit_id,names,ids,args.timezone, order["rooms"])
            stage.rename(target)
    print(f"Prepared {len(names)} sensor configurations and monitor.\n{target}\nPrint {target/'setup-and-labels.html'}")


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args):
        return None


def check(args):
    folder=args.store / args.kit
    kit=read_json(folder / "kit.json")
    credentials=yaml.safe_load((folder / "secrets.yaml").read_text())
    token=base64.b64encode((credentials['web_username']+':'+credentials['web_password']).encode()).decode()
    opener=urllib.request.build_opener(urllib.request.ProxyHandler({}),NoRedirect())
    def request(host,path,auth=True):
        headers={'Authorization':'Basic '+token} if auth else {}
        with opener.open(urllib.request.Request('http://'+host+path, headers=headers),timeout=6) as response:
            return response.read(64000)
    monitor=str(ipaddress.IPv4Address(kit["monitor"]))
    try:
        request(monitor,"/rooms",False)
    except urllib.error.HTTPError as error:
        if error.code!=401:
            raise ValueError(f"Expected dashboard authentication challenge, received {error.code}.") from None
    else:
        raise ValueError("Dashboard allowed access without a password.")
    if b'Hearthbeat' not in request(monitor,"/rooms"):
        raise ValueError("Monitor dashboard could not be identified.")
    health=json.loads(request(monitor,"/rooms/data"))
    if health.get("kitId")!=kit['id'] or len(health.get("rooms",[]))!=len(kit['rooms']):
        raise ValueError("Monitor identity or room count does not match this order.")
    for room,state in zip(kit['rooms'],health["rooms"]):
        actual=json.loads(request(room["host"],"/text_sensor/Packing%20sensor%20ID"))["state"]
        if chip_id(actual)!=room["id"] or state["name"]!=room["name"] or state["online"] is not True:
            raise ValueError(f"Check assignment, power and Wi-Fi for {room['name']}.")
        print(f"OK  {room['name']}  {room['id']}")
    print("Passed local dashboard, login, sensor identity and room checks.")


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--store",type=Path,default=STORE)
    sub=parser.add_subparsers(required=True)
    prepare=sub.add_parser("create")
    prepare.add_argument("order",type=Path)
    prepare.add_argument("--sensor-id",action="append")
    prepare.add_argument("--timezone",default="UTC")
    prepare.set_defaults(run=create)
    verify=sub.add_parser("check")
    verify.add_argument("kit",type=lambda s:s if ORDER_ID.fullmatch(s) else parser.error("Invalid kit ID"))
    verify.set_defaults(run=check)
    args=parser.parse_args()
    os.umask(0o077)
    try:
        args.run(args)
    except (ValueError,KeyError,OSError,EOFError,ZoneInfoNotFoundError) as error:
        parser.exit(1,f"Packing station: {error}\n")


if __name__ == "__main__":
    main()
