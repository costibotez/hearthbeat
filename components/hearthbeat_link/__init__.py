import re

from esphome import automation, codegen as cg, config_validation as cv
from esphome.components import socket
from esphome.const import CONF_ID

DEPENDENCIES = ["esp32", "wifi"]

ns = cg.esphome_ns.namespace("hearthbeat_link")
Link = ns.class_("Link", cg.Component)
Sample = ns.struct("Sample")
Role = ns.enum("Role", is_class=True)
ROLES = {name.lower(): getattr(Role, name) for name in ("BEDROOM", "RELAY", "MONITOR")}
SampleTrigger = ns.class_("SampleTrigger", automation.Trigger.template(Sample))


def mac(value):
    value = cv.string_strict(value)
    if not re.fullmatch(r"(?:[\da-fA-F]{2}:){5}[\da-fA-F]{2}", value, re.ASCII):
        raise cv.Invalid("Enter the full Wi-Fi station MAC address")
    address = bytes.fromhex(value.replace(":", ""))
    if not any(address) or address[0] & 1:
        raise cv.Invalid("Expected a unicast station MAC address")
    return address


def validate(config):
    role = config["role"]
    if role in ("bedroom", "monitor") and not config.get("relays"):
        raise cv.Invalid("Configure trusted relays in preference order")
    if len(set(config.get("relays", ()))) != len(config.get("relays", ())):
        raise cv.Invalid("Relay MAC addresses must be distinct")
    if role in ("bedroom", "relay") and "bedroom_mac" not in config:
        raise cv.Invalid("Both the bedroom and relays need the bedroom station MAC")
    if role == "bedroom" and config["bedroom_mac"] in config["relays"]:
        raise cv.Invalid("The bedroom cannot also be its own relay")
    if role == "relay":
        if "monitor_mac" not in config:
            raise cv.Invalid("Configure the panel station MAC")
        if config["bedroom_mac"] == config["monitor_mac"]:
            raise cv.Invalid("The bedroom and monitor must be different devices")
    if role != "bedroom":
        socket.consume_sockets(1, "hearthbeat_link", socket.SocketType.UDP)(config)
    return config


def link_key(value):
    value = cv.string_strict(value)
    if not re.fullmatch(r"[a-fA-F0-9]{64}", value) or int(value, 16) == 0:
        raise cv.Invalid("Expected a random 32-byte key as 64 hex digits")
    return value


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(Link),
            cv.Required("role"): cv.enum(ROLES, lower=True),
            cv.Required("key"): link_key,
            cv.Optional("bedroom_mac"): mac,
            cv.Optional("monitor_mac"): mac,
            cv.Optional("relays"): cv.All(cv.ensure_list(mac), cv.Length(min=1, max=3)),
            cv.Optional("on_sample"): automation.validate_automation(
                {cv.GenerateID("trigger_id"): cv.declare_id(SampleTrigger)}
            ),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    validate,
)


def array(value):
    return cg.RawExpression("{" + ", ".join(f"0x{byte:02x}" for byte in value) + "}")


async def to_code(config):
    link = cg.new_Pvariable(config[CONF_ID], config["role"], array(bytes.fromhex(config["key"])))
    await cg.register_component(link, config)
    for field in ("bedroom_mac", "monitor_mac"):
        if field in config:
            cg.add(getattr(link, f"set_{field}")(array(config[field])))
    for peer in config.get("relays", ()):
        cg.add(link.add_relay(array(peer)))
    for conf in config.get("on_sample", ()):
        trigger = cg.new_Pvariable(conf["trigger_id"], link)
        await automation.build_automation(trigger, [(Sample, "sample")], conf)
