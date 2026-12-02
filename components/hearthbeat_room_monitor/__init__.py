import re

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components.esp32 import include_builtin_idf_component
from esphome.const import CONF_ID, CONF_NAME, CONF_PASSWORD, CONF_USERNAME

DEPENDENCIES = ["esp32", "display", "mdns", "web_server", "wifi"]
AUTO_LOAD = ["json"]

CONF_HOST = "host"
CONF_LOGO = "logo"
CONF_ROOMS = "rooms"
monitor_ns = cg.esphome_ns.namespace("hearthbeat_room_monitor")
RoomMonitor = monitor_ns.class_("RoomMonitor", cg.Component)
HOST_LABEL = re.compile(r"[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?")


def room_host(value):
    host = cv.string_strict(value).lower()
    if len(host) > 253 or any(not HOST_LABEL.fullmatch(label) for label in host.split(".")):
        raise cv.Invalid("Expected an IPv4 address or a hostname, without a URL or port")
    return host


def unique_rooms(rooms):
    if len({room[CONF_HOST].lower() for room in rooms}) != len(rooms):
        raise cv.Invalid("Each room needs a different sensor host")
    return rooms


ROOM_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_NAME): cv.All(cv.string_strict, cv.Length(min=1, max=32)),
        cv.Required(CONF_HOST): room_host,
        cv.Optional("mode", default="sleep"): cv.one_of("sleep", "presence"),
        cv.Optional(CONF_USERNAME): cv.string_strict,
        cv.Optional(CONF_PASSWORD): cv.string_strict,
    }
)

def validate_monitor(config):
    if config["vital_history"] and not config["operations"]:
        raise cv.Invalid("Vital history requires room operations")
    if "relay_host" in config and config["relay_host"] not in {
        room[CONF_HOST] for room in config[CONF_ROOMS]
    }:
        raise cv.Invalid("The relay fallback host must match a configured room")
    return config


CONFIG_SCHEMA = cv.All(cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(RoomMonitor),
        cv.Required(CONF_USERNAME): cv.string_strict,
        cv.Required(CONF_PASSWORD): cv.string_strict,
        cv.Required(CONF_LOGO): cv.file_,
        cv.Optional("relay_host"): room_host,
        cv.Optional("operations", default=False): cv.boolean,
        cv.Optional("vital_history", default=False): cv.boolean,
        cv.Optional("kit_id"): cv.All(cv.string_strict, cv.Length(min=1, max=32)),
        cv.Required(CONF_ROOMS): cv.All(
            cv.ensure_list(ROOM_SCHEMA), cv.Length(min=1, max=4), unique_rooms
        ),
    }
).extend(cv.COMPONENT_SCHEMA), validate_monitor)


async def to_code(config):
    include_builtin_idf_component("esp_http_client")
    monitor = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(monitor, config)
    cg.add(monitor.set_logo(config[CONF_LOGO].read_text(encoding="utf-8")))
    if "kit_id" in config:
        cg.add(monitor.set_kit_id(config["kit_id"]))
    if "relay_host" in config:
        cg.add(monitor.set_relay_host(config["relay_host"]))
    if config["operations"]:
        cg.add(monitor.set_operations(True, config["vital_history"]))
    for index, room in enumerate(config[CONF_ROOMS]):
        cg.add(
            monitor.set_room(
                index,
                room[CONF_NAME],
                room[CONF_HOST].lower(),
                room.get(CONF_USERNAME, config[CONF_USERNAME]),
                room.get(CONF_PASSWORD, config[CONF_PASSWORD]),
                room["mode"] == "sleep",
            )
        )
