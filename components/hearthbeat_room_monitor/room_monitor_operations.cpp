#include "hearthbeat_room_monitor.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cstring>
#include <new>
#include <string_view>

#include "esp_timer.h"
#include "nvs.h"
#include "esphome/components/json/json_util.h"
#include "esphome/core/application.h"

namespace esphome::hearthbeat_room_monitor {
namespace {

uint64_t uptime_ms() { return esp_timer_get_time() / 1000; }

uint32_t system_epoch() {
  const auto epoch = std::time(nullptr);
  return epoch >= RoomHistory::VALID_CLOCK ? uint32_t(epoch) : 0;
}

void age(JsonObject row, const char *key, uint64_t value) {
  if (value == UINT32_MAX || value == UINT64_MAX)
    row[key] = nullptr;
  else
    row[key] = value / 1000;
}

uint64_t since(uint64_t now, uint64_t time) {
  return time != 0 && now >= time ? now - time : UINT64_MAX;
}

uint8_t history_metric(const std::optional<float> &value) {
  return value && std::isfinite(*value) && *value >= 1 && *value < 255 ? uint8_t(std::lround(*value)) : 0;
}

std::string firmware_label(uint32_t hash, uint32_t epoch) {
  char value[64];
  if (epoch >= RoomHistory::VALID_CLOCK) {
    const std::time_t timestamp = epoch;
    std::tm date{};
    char utc[24]{};
    gmtime_r(&timestamp, &date);
    std::strftime(utc, sizeof(utc), "%Y-%m-%d %H:%M", &date);
    std::snprintf(value, sizeof(value), "0x%08lx · %s UTC", (unsigned long) hash, utc);
  } else {
    std::snprintf(value, sizeof(value), "0x%08lx", (unsigned long) hash);
  }
  return value;
}

uint32_t fingerprint(const std::string &build) {
  const auto marker = build.find("0x");
  if (marker == std::string::npos)
    return 0;
  return static_cast<uint32_t>(std::strtoul(build.c_str() + marker + 2, nullptr, 16));
}

}  // namespace

void RoomMonitor::set_operations(bool enabled, bool vital_history) {
  if (enabled) {
    operations_.reset(new (std::nothrow) Operations());
    if (operations_ && vital_history)
      operations_->vitals.reset(new (std::nothrow) RoomHistory::Vitals());
  }
}

uint32_t RoomMonitor::wall_time() const {
  if (const auto epoch = system_epoch())
    return epoch;
  const auto base = operations_->clock_epoch_base.load();
  return base ? base + uint32_t(uptime_ms() / 1000) : 0;
}

void RoomMonitor::set_history_clock(AsyncWebServerRequest *request) {
  const auto supplied = request->arg("epoch");
  if (supplied.size() != 10 ||
      supplied.find_first_not_of("0123456789") != std::string::npos) {
    request->send(409);
    return;
  }
  const uint64_t epoch = std::strtoull(supplied.c_str(), nullptr, 10);
  const uint64_t uptime_seconds = uptime_ms() / 1000;
  if (epoch < RoomHistory::VALID_CLOCK || epoch > 4102444800ULL || epoch <= uptime_seconds ||
      epoch + 86400 < uint64_t(App.get_build_time())) {
    request->send(409);
    return;
  }
  uint32_t empty = 0;
  if (!system_epoch())
    operations_->clock_epoch_base.compare_exchange_strong(empty, uint32_t(epoch - uptime_seconds));
  request->send(200);
}

void RoomMonitor::set_alert_sender(AlertSender sender) {
  if (operations_)
    operations_->send_alert = std::move(sender);
}

const char *RoomMonitor::cause_name(Cause cause) {
  switch (cause) {
    case Cause::DNS: return "dns";
    case Cause::HTTP: return "http";
    case Cause::LOGIN: return "login";
    case Cause::RADAR: return "radar";
    case Cause::WIFI: return "wifi";
    case Cause::RELAY_EXPIRED: return "relay-expired";
    case Cause::RELAY_SWITCH: return "relay-switch";
    default: return "";
  }
}

const char *RoomMonitor::path_name(const Status &status) {
  if (status.relay)
    return status.relay;
  if (status.connection == Connection::ONLINE)
    return "Wi-Fi";
  return status.connection == Connection::WAITING ? "Waiting" : "Offline";
}

void RoomMonitor::note_relay(size_t index, const char *name, uint32_t heartbeat_age, uint32_t sample_age,
                             uint32_t radar_age, uint32_t build_hash, uint32_t build_time, int rssi) {
  if (!operations_)
    return;
  std::lock_guard<std::mutex> guard(lock_);
  operations_->relays.at(index) = {name, heartbeat_age, sample_age, radar_age, build_hash, build_time, rssi};
  if (sample_age < 20000 && build_hash != 0 && relay_status_.relay &&
      std::strcmp(relay_status_.relay, name) == 0) {
    for (size_t room = 0; room < room_count_; ++room) {
      if (rooms_[room].host == relay_host_) {
        const auto &previous = operations_->firmware[room];
        const std::string_view existing(previous.build.data());
        if (previous.fingerprint != build_hash || existing.ends_with(" UTC"))
          record_firmware(room, firmware_label(build_hash, build_time), wall_time());
        break;
      }
    }
  }
}

void RoomMonitor::record_firmware(size_t index, const std::string &build, uint32_t epoch) {
  if (build.empty())
    return;
  auto &previous = operations_->firmware[index];
  const uint32_t id = fingerprint(build);
  if (build == previous.build.data()) {
    if (previous.change_seen == UINT32_MAX && epoch != 0) {
      previous.change_seen = epoch;
      operations_->firmware_dirty = true;
    }
    return;
  }
  const std::string_view old_build(previous.build.data());
  const bool same_format = index == ROOM_COUNT || old_build.ends_with(" UTC") == build.ends_with(" UTC");
  if (id != 0 && previous.fingerprint != 0 && (id != previous.fingerprint || same_format))
    previous.change_seen = epoch == 0 ? UINT32_MAX : epoch;
  previous.fingerprint = id;
  std::snprintf(previous.build.data(), previous.build.size(), "%s", build.c_str());
  operations_->firmware_dirty = true;
}

void RoomMonitor::load_operations() {
  if (!operations_)
    return;
  nvs_handle_t handle;
  if (nvs_open("hb_monitor", NVS_READONLY, &handle) == ESP_OK) {
    size_t history_size = sizeof(RoomHistory);
    if (nvs_get_blob(handle, "history2", &operations_->history, &history_size) != ESP_OK ||
        history_size != sizeof(RoomHistory)) {
      operations_->history.newest = 0;
      operations_->history.data.fill(0);
    }
    if (operations_->vitals && operations_->history.newest) {
      uint32_t last_slot = 0;
      size_t vital_size = sizeof(RoomHistory::Vitals);
      if (nvs_get_u32(handle, "vitals_slot", &last_slot) == ESP_OK && last_slot == operations_->history.newest)
        nvs_get_blob(handle, "vitals2", operations_->vitals.get(), &vital_size);
    }
    size_t firmware_size = sizeof(operations_->firmware);
    if (nvs_get_blob(handle, "firmware1", &operations_->firmware, &firmware_size) != ESP_OK ||
        firmware_size != sizeof(operations_->firmware))
      operations_->firmware = {};
    nvs_close(handle);
    for (auto &firmware : operations_->firmware)
      firmware.build.back() = '\0';
  }

}

void RoomMonitor::persist_operations(uint32_t epoch) {
  auto &ops = *operations_;
  const bool save_history = ops.history_dirty && epoch != 0 &&
      (ops.last_history_save == 0 || epoch >= ops.last_history_save + 3600);
  if (!ops.firmware_dirty && !save_history)
    return;
  nvs_handle_t handle;
  if (nvs_open("hb_monitor", NVS_READWRITE, &handle) != ESP_OK)
    return;
  bool saved_history = save_history &&
      nvs_set_blob(handle, "history2", &ops.history, sizeof(ops.history)) == ESP_OK;
  if (saved_history && ops.vitals) {
    saved_history = nvs_set_blob(handle, "vitals2", ops.vitals.get(), sizeof(RoomHistory::Vitals)) == ESP_OK &&
        nvs_set_u32(handle, "vitals_slot", ops.history.newest) == ESP_OK;
  }
  bool saved_firmware = ops.firmware_dirty &&
      nvs_set_blob(handle, "firmware1", &ops.firmware, sizeof(ops.firmware)) == ESP_OK;
  if (nvs_commit(handle) == ESP_OK) {
    if (saved_history) {
      ops.history_dirty = false;
      ops.last_history_save = epoch;
    }
    if (saved_firmware)
      ops.firmware_dirty = false;
  }
  nvs_close(handle);
}

void RoomMonitor::probe_operations(size_t index, const Room &room, const std::string &address, uint64_t now) {
  auto &ops = *operations_;
  // Rotate one diagnostic endpoint per successful poll to keep the room readings responsive.
  if (ops.last_probe[index] != 0 && now - ops.last_probe[index] < 18000)
    return;
  ops.last_probe[index] = now;
  const auto field = ops.next_probe[index]++ % 3;
  const char *endpoints[] = {"/text_sensor/Firmware%20version", "/sensor/WiFi%20signal",
                             "/sensor/Last%20radar%20reading%20age"};
  const Reply response = get(room, address, endpoints[field]);
  if (response.code != 200)
    return;
  json::parse_json(response.body, [&](JsonObject body) {
    std::lock_guard<std::mutex> guard(lock_);
    if (field == 0) {
      record_firmware(index, body["state"] | "", wall_time());
    } else if (body["value"].is<float>()) {
      const auto value = body["value"].as<float>();
      if (field == 1 && std::isfinite(value) && value < 0 && value >= -127)
        ops.rssi[index] = int(value);
      if (field == 2 && std::isfinite(value) && value >= 0 && value <= 86400) {
        const auto age_ms = uint64_t(value * 1000);
        const auto read_at = uptime_ms();
        ops.radar_at[index] = read_at > age_ms ? read_at - age_ms : 0;
      }
    }
    return true;
  });
}

void RoomMonitor::update_operations() {
  if (!operations_)
    return;
  const auto current = snapshot();
  const auto now = uptime_ms();
  const auto epoch = wall_time();
  auto &ops = *operations_;
  RoomHistory::Bin bin;
  {
    std::lock_guard<std::mutex> guard(lock_);
    char clock[Application::BUILD_TIME_STR_SIZE];
    App.get_build_time_string(clock);
    char build[80];
    std::snprintf(build, sizeof(build), "0x%08lx · %s", (unsigned long) App.get_config_hash(), clock);
    record_firmware(ROOM_COUNT, build, epoch);
    if (epoch != 0) {
      for (auto &firmware : ops.firmware) {
        if (firmware.change_seen == UINT32_MAX) {
          firmware.change_seen = epoch;
          ops.firmware_dirty = true;
        }
      }
    }

    for (size_t index = 0; index < room_count_; ++index) {
      const auto &status = current[index];
      const char *path = path_name(status);
      const bool online = status.connection == Connection::ONLINE;
      const bool known = status.connection != Connection::WAITING;
      if (known && (!ops.last_path[index] || std::strcmp(ops.last_path[index], path) != 0 ||
                    ops.last_cause[index] != status.cause)) {
        bool relay_switch = false;
        if (status.relay && ops.last_path[index] && std::strcmp(ops.last_path[index], path) != 0) {
          for (const auto &relay : ops.relays)
            relay_switch |= relay.name && std::strcmp(relay.name, ops.last_path[index]) == 0;
        }
        const auto cause = relay_switch ? Cause::RELAY_SWITCH : status.cause;
        ops.changes[ops.change_count++ % Operations::EVENTS] = {epoch, path, cause, uint8_t(index)};
        ops.last_path[index] = path;
        ops.last_cause[index] = status.cause;
      }
      if (known) {
        bin.state[index] = RoomHistory::KNOWN |
            (online && status.occupied ? RoomHistory::OCCUPIED : 0) |
            (!online ? RoomHistory::OUTAGE : 0);
        if (ops.vitals && online && status.occupied) {
          bin.pulse[index] = history_metric(status.pulse);
          bin.breathing[index] = history_metric(status.breathing);
        }
      }
    }
    ops.history_dirty |= ops.history.update(epoch, bin, ops.vitals.get());
    persist_operations(epoch);
  }
  if (!ops.send_alert)
    return;
  if (ops.pending_alert_room) {
    const int result = ops.alert_result.exchange(INT32_MIN);
    if (result != INT32_MIN) {
      const auto index = *ops.pending_alert_room;
      ops.last_alert_result = result == 0 ? -1 : result;
      // A transport failure may come after Telegram accepted the request. Avoid a duplicate retry.
      if (result == 200 || result == -1)
        ops.alerts[index].delivered(ops.pending_alert_kind);
      else
        ops.retry_alert_at[index] = now + 60000;
      ops.pending_alert_room.reset();
    }
  }
  for (size_t index = 0; index < room_count_; ++index) {
    const auto connection = current[index].connection;
    const auto event = ops.alerts[index].evaluate(now, connection != Connection::WAITING, connection != Connection::ONLINE);
    if (event == OutageAlert::Event::NONE || ops.pending_alert_room || now < ops.retry_alert_at[index])
      continue;
    if (ops.send_alert(room_name(index), event == OutageAlert::Event::RECOVERED,
                       [&ops](int result) { ops.alert_result = result; })) {
      ops.pending_alert_kind = event;
      ops.pending_alert_room = index;
    } else {
      ops.retry_alert_at[index] = now + 30000;
    }
  }
}

void RoomMonitor::read_history(AsyncWebServerRequest *request) {
  const auto selected = request->arg("room");
  if (selected.size() != 1 || selected[0] < '1' || size_t(selected[0] - '1') >= room_count_) {
    request->send(409);
    return;
  }
  const size_t room_index = selected[0] - '1';
  const auto name = room_name(room_index);
  const auto epoch = wall_time();
  const auto data = json::build_json([&](JsonObject root) {
    std::lock_guard<std::mutex> guard(lock_);
    const auto &ops = *operations_;
    root["clockSynced"] = epoch != 0;
    root["name"] = name;
    root["vitals"] = bool(ops.vitals);
    auto hours = root["hours"].to<JsonArray>();
    if (epoch == 0)
      return;
    const uint32_t current_slot = epoch / RoomHistory::BIN_SECONDS;
    for (uint32_t hour = 0; hour < 24; ++hour) {
      const uint32_t end = current_slot - (23 - hour) * 12;
      unsigned occupied = 0, outage = 0, known = 0, pulse = 0, breathing = 0, pn = 0, bn = 0;
      for (uint32_t slot = end - 11; slot <= end; ++slot) {
        const auto bin = ops.history.bin(slot, ops.vitals.get());
        const auto flags = bin.state[room_index];
        occupied += bool(flags & RoomHistory::OCCUPIED);
        outage += bool(flags & RoomHistory::OUTAGE);
        known += bool(flags & RoomHistory::KNOWN);
        pulse += bin.pulse[room_index];
        breathing += bin.breathing[room_index];
        pn += bool(bin.pulse[room_index]);
        bn += bool(bin.breathing[room_index]);
      }
      auto row = hours.add<JsonArray>();
      row.add((end - 11) * RoomHistory::BIN_SECONDS);
      row.add(known);
      row.add(occupied);
      row.add(outage);
      if (ops.vitals) {
        if (pn) row.add(pulse / pn); else row.add(nullptr);
        if (bn) row.add(breathing / bn); else row.add(nullptr);
      }
    }
  });
  request->send(200, "application/json; charset=utf-8", data.c_str());
}

void RoomMonitor::read_operations(AsyncWebServerRequest *request) {
  // Keep the HTTP server's stack free of the four-room display snapshot.
  const std::unique_ptr<std::array<Status, ROOM_COUNT>> current(
      new (std::nothrow) std::array<Status, ROOM_COUNT>(snapshot()));
  if (!current) {
    request->send(500);
    return;
  }
  const auto now = uptime_ms();
  std::array<std::string, ROOM_COUNT> names;
  for (size_t index = 0; index < room_count_; ++index)
    names[index] = room_name(index);
  const auto data = json::build_json([&](JsonObject root) {
    std::lock_guard<std::mutex> guard(lock_);
    const auto &ops = *operations_;
    root["clockSynced"] = wall_time() != 0;
    root["clockSource"] = system_epoch() ? "network" :
                          operations_->clock_epoch_base.load() ? "dashboard" : "waiting";
    root["alertsEnabled"] = bool(ops.send_alert);
    root["alertResult"] = ops.last_alert_result.load();
    auto rooms = root["rooms"].to<JsonArray>();
    auto firmware = root["firmware"].to<JsonArray>();
    for (size_t index = 0; index < room_count_; ++index) {
      const auto &status = (*current)[index];
      auto row = rooms.add<JsonObject>();
      row["name"] = names[index];
      row["path"] = path_name(status);
      row["reason"] = cause_name(status.cause);
      age(row, "sampleAge", status.connection == Connection::ONLINE ? since(now, status.checked_at) : UINT64_MAX);
      age(row, "heartbeatAge", since(now, status.heartbeat_at));
      auto radar = since(now, ops.radar_at[index]);
      if (status.relay) {
        radar = UINT32_MAX;
        for (const auto &relay : ops.relays)
          if (relay.name && std::strcmp(relay.name, status.relay) == 0)
            radar = relay.radar_age;
      }
      age(row, "radarAge", radar);
      if (ops.rssi[index] != 0 && !status.relay && status.connection == Connection::ONLINE)
        row["rssi"] = ops.rssi[index];
      auto info = firmware.add<JsonObject>();
      info["name"] = names[index];
      info["build"] = ops.firmware[index].build.data();
      info["changeSeen"] = ops.firmware[index].change_seen == UINT32_MAX ? 0 : ops.firmware[index].change_seen;
      info["recovery"] = "radar";
    }
    auto panel = firmware.add<JsonObject>();
    panel["name"] = "Touchscreen";
    panel["build"] = ops.firmware[ROOM_COUNT].build.data();
    panel["changeSeen"] = ops.firmware[ROOM_COUNT].change_seen == UINT32_MAX ? 0 : ops.firmware[ROOM_COUNT].change_seen;
    panel["recovery"] = "panel";
    auto relays = root["relays"].to<JsonArray>();
    for (const auto &relay : ops.relays) {
      if (!relay.name)
        continue;
      auto row = relays.add<JsonObject>();
      row["name"] = relay.name;
      age(row, "heartbeatAge", relay.heartbeat_age);
      age(row, "sampleAge", relay.sample_age);
      if (relay.rssi != 0 && relay.heartbeat_age < 20000)
        row["rssi"] = relay.rssi;
    }
    auto changes = root["changes"].to<JsonArray>();
    for (size_t i = 0; i < std::min(ops.change_count, Operations::EVENTS); ++i) {
      const auto &change = ops.changes[(ops.change_count - 1 - i) % Operations::EVENTS];
      auto row = changes.add<JsonArray>();
      row.add(change.time);
      row.add(names[change.room]);
      row.add(change.path);
      row.add(cause_name(change.cause));
    }
  });
  request->send(200, "application/json; charset=utf-8", data.c_str());
}

}  // namespace esphome::hearthbeat_room_monitor
