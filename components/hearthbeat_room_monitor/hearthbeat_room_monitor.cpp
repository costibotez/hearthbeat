#include "hearthbeat_room_monitor.h"
#include "room_monitor_page.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <utility>

#include "esp_http_client.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/ip4_addr.h"
#include "mdns.h"
#include "nvs.h"
#include "esphome/core/helpers.h"

#include "esphome/components/json/json_util.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/log.h"

namespace esphome::hearthbeat_room_monitor {
namespace {

constexpr auto TAG = "room_monitor";
constexpr Color BACKGROUND(243, 244, 248);
constexpr Color CARD(255, 255, 255);
constexpr Color BORDER(219, 231, 235);
constexpr Color INK(29, 29, 33);
constexpr Color MUTED(85, 88, 99);
constexpr Color TEAL(3, 104, 91);
constexpr Color MINT(223, 244, 237);
constexpr Color BLUE(47, 84, 106);
constexpr Color MIST(231, 241, 247);
constexpr Color AMBER(144, 79, 28);
constexpr Color SAND(255, 240, 221);
constexpr Color PULSE(163, 42, 63);
constexpr Color BREATH(35, 89, 151);
constexpr Color DISTANCE(103, 62, 154);

constexpr int CARD_LEFT = 12;
constexpr int CARD_TOP = 50;
constexpr int CARD_WIDTH = 144;
constexpr int CARD_HEIGHT = 82;
constexpr int CARD_STEP_X = 152;
constexpr int CARD_STEP_Y = 92;
constexpr int BACK_HEIGHT = 49;
constexpr const char *KEY_ROWS[] = {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm^ <"};
constexpr int KEY_TOP = 80;
constexpr int KEY_HEIGHT = 40;
constexpr int KEY_WIDTH = 32;
constexpr size_t NAME_BYTES = 32;

constexpr int TAP_TRAVEL = 20;
constexpr int SWIPE_TRAVEL = 40;
constexpr int LANGUAGE_SWIPE_TRAVEL = 26;
constexpr int LANGUAGE_HINT_TOP = 225;

constexpr std::optional<bool> language_for_swipe(int dx, int dy) {
  const int horizontal = dx < 0 ? -dx : dx;
  const int vertical = dy < 0 ? -dy : dy;
  if (vertical < LANGUAGE_SWIPE_TRAVEL || vertical <= horizontal) return std::nullopt;
  return dy < 0;  // Up shows Romanian, down shows English.
}

static_assert(language_for_swipe(12, -26) == true && language_for_swipe(-10, 26) == false);
static_assert(!language_for_swipe(65, -40) && !language_for_swipe(0, -25));

constexpr bool back_area(int x, int y) {
  return x >= 0 && x < 320 && y >= 0 && y < BACK_HEIGHT;
}

constexpr int room_at(int x, int y) {
  for (int index = 0; index < 4; ++index) {
    const int left = CARD_LEFT + (index % 2) * CARD_STEP_X;
    const int top = CARD_TOP + (index / 2) * CARD_STEP_Y;
    if (x >= left && x < left + CARD_WIDTH && y >= top && y < top + CARD_HEIGHT)
      return index;
  }
  return -1;
}

constexpr int navigate(int selected, int x, int y, int travel) {
  if (selected >= 0) {
    if (travel >= SWIPE_TRAVEL || back_area(x, y))
      return -1;
    return selected;
  }
  return travel <= TAP_TRAVEL ? room_at(x, y) : -1;
}

static_assert(back_area(0, 0) && back_area(319, 48) && !back_area(100, 50));
static_assert(navigate(-1, 12, 50, 0) == 0 && navigate(-1, 307, 50, 0) == 1);
static_assert(navigate(-1, 12, 223, 0) == 2 && navigate(-1, 307, 223, 0) == 3);
static_assert(navigate(-1, 160, 100, 0) == -1 && navigate(-1, 140, 34, 0) == -1);
static_assert(navigate(1, 55, 24, 28) == -1);  // Tap All rooms with some movement.
static_assert(navigate(0, 90, 120, 42) == -1); // Short swipe out of a room.
static_assert(navigate(2, 90, 120, 3) == 2);   // Tap on a reading.
static_assert(navigate(-1, 90, 120, 75) == -1); // A swipe won't open an overview card.

uint64_t now_ms() { return esp_timer_get_time() / 1000; }

const char *localized(bool romanian, const char *english, const char *romanian_text) {
  return romanian ? romanian_text : english;
}

std::string translated_room_name(const std::string &name) {
  constexpr std::pair<const char *, const char *> names[] = {
    {"Living room", "Sufragerie"},
    {"Bedroom", "Dormitor"},
    {"Bathroom", "Baie"},
    {"Kitchen", "Bucătărie"},
  };
  for (const auto &[english, romanian] : names)
    if (str_equals_case_insensitive(name, english)) return romanian;
  return name;
}

std::string translated_summary(std::string_view text) {
  constexpr std::pair<std::string_view, const char *> labels[] = {
    {"Nobody in the room", "Cameră liberă"},
    {"Present, calm", "Prezent, calm"},
    {"Present, moving", "Prezent, în mișcare"},
    {"Present, measuring...", "Se măsoară semnele vitale…"},
    {"Present, too far for vital signs", "Prezent, prea departe pentru măsurare"},
    {"Visitor present, readings uncertain", "Vizitator prezent, măsurători incerte"},
    {"In bed, resting", "În pat, se odihnește"},
    {"Radar not responding", "Radarul nu răspunde"},
    {"Fast breathing", "Respirație rapidă"},
    {"Slow breathing", "Respirație lentă"},
    {"High heart rate", "Puls ridicat"},
    {"Low heart rate", "Puls scăzut"},
    {"Nobody seen for too long", "Nicio prezență de mult timp"},
  };
  const bool alert = text.starts_with("ALERT: ");
  if (alert) text.remove_prefix(7);
  for (const auto &[english, romanian] : labels)
    if (text == english) return std::string(alert ? "ALERTĂ: " : "") + romanian;
  return std::string(alert ? "ALERTĂ: " : "") + std::string(text);
}

std::string translated_last_seen(std::string_view text) {
  if (text == "Now") return "Acum";
  if (text == "Unknown") return "Necunoscut";
  if (text == "Not seen since start") return "Nicio prezență de la pornire";
  if (text.ends_with(" ago")) return "Acum " + std::string(text.substr(0, text.size() - 4));
  return std::string(text);
}

void fill_rounded(display::Display &screen, int x, int y, int width, int height, int radius, Color color) {
  screen.filled_rectangle(x + radius, y, width - 2 * radius, height, color);
  screen.filled_rectangle(x, y + radius, width, height - 2 * radius, color);
  screen.filled_circle(x + radius, y + radius, radius, color);
  screen.filled_circle(x + width - radius - 1, y + radius, radius, color);
  screen.filled_circle(x + radius, y + height - radius - 1, radius, color);
  screen.filled_circle(x + width - radius - 1, y + height - radius - 1, radius, color);
}

}  // namespace

void RoomMonitor::set_room(unsigned index, const char *name, const char *host,
                           const char *username, const char *password, bool sleep_readings) {
  rooms_.at(index) = {name, host, username, password, sleep_readings};
  room_count_ = std::max(room_count_, size_t(index + 1));
}

void RoomMonitor::set_relay_sample(const char *relay, const char *relay_host, uint32_t relay_ip,
                                   bool presence_known, bool occupied, float pulse, float breathing, float distance_cm, const char *summary, const char *last_seen,
                                   uint32_t age_ms, uint32_t ttl_ms) {
  const uint64_t now = now_ms();
  if (age_ms >= ttl_ms)
    return;
  Status next;
  next.connection = presence_known ? Connection::ONLINE : Connection::UNAVAILABLE;
  next.cause = presence_known ? Cause::NONE : Cause::RADAR;
  next.checked_at = now >= age_ms ? now - age_ms : 1;
  next.heartbeat_at = now;
  next.occupied = presence_known && occupied;
  next.relay = relay;
  next.summary = summary;
  next.last_seen = last_seen;
  if (next.occupied) {
    if (std::isfinite(pulse) && pulse > 0)
      next.pulse = pulse;
    if (std::isfinite(breathing) && breathing > 0)
      next.breathing = breathing;
    if (std::isfinite(distance_cm) && distance_cm >= 0)
      next.distance = distance_cm / 100.0f;
  }
  std::lock_guard<std::mutex> guard(lock_);
  for (size_t index = 0; index < room_count_; ++index) {
    if (rooms_[index].host == relay_host) {
      relay_addresses_[index] = {relay_ip, now + ttl_ms - age_ms};
      break;
    }
  }
  if (now >= relay_expires_at_ || next.checked_at >= relay_status_.checked_at) {
    relay_status_ = std::move(next);
    relay_expires_at_ = now + ttl_ms - age_ms;
  }
}

void RoomMonitor::setup() {
  load_language();
  load_operations();
  if (!kit_id_.empty())
    load_names();
  web_server_base::global_web_server_base->add_handler(this);
  if (xTaskCreate(worker_entry, "room-monitor", 6144, this, 1, nullptr) != pdPASS) {
    ESP_LOGE(TAG, "Could not start sensor polling");
    mark_failed();
  }
}

void RoomMonitor::worker_entry(void *context) {
  static_cast<RoomMonitor *>(context)->poll();
}

void RoomMonitor::poll() {
  while (true) {
    for (size_t index = 0; index < room_count_; ++index) {
      poll_room(index);
      vTaskDelay(pdMS_TO_TICKS(50));
    }
    vTaskDelay(pdMS_TO_TICKS(8000));
  }
}

void RoomMonitor::poll_room(size_t index) {
  const Room &room = rooms_[index];
  Status updated;
  updated.connection = Connection::OFFLINE;
  updated.cause = Cause::DNS;
  std::string operations_address;
  ip4_addr_t online_address{};
  if (wifi::global_wifi_component->is_connected()) {
    std::string address = relay_address(index);
    if (address.empty())
      address = resolve(room.host);
    if (!address.empty()) {
      updated.cause = Cause::HTTP;
      const Reply presence = get(room, address, "/binary_sensor/Presence");
      if (presence.code == 200)
        updated.heartbeat_at = now_ms();
      if (presence.code == 401 || presence.code == 403) {
        updated.connection = Connection::LOGIN_REQUIRED;
        updated.cause = Cause::LOGIN;
      } else if (presence.code > 0) {
        updated.connection = Connection::UNAVAILABLE;
        updated.cause = presence.code == 200 ? Cause::RADAR : Cause::HTTP;
        if (presence.code == 200 && json::parse_json(presence.body, [&](JsonObject body) {
              if (!body["value"].is<bool>())
                return false;
              updated.occupied = body["value"].as<bool>();
              return true;
            })) {
          updated.connection = Connection::ONLINE;
          updated.cause = Cause::NONE;
          if (operations_)
            operations_address = address;
          ip4addr_aton(address.c_str(), &online_address);
          updated.checked_at = now_ms();
          updated.summary = read_text(room, address, "/text_sensor/Status");
          updated.last_seen = read_text(room, address, "/text_sensor/Last%20seen");
          if (updated.occupied) {
            if (room.sleep_readings) {
              updated.pulse = read_metric(room, address, "/sensor/Heart%20rate%201%20min%20average",
                                          "/sensor/Heart%20rate");
              updated.breathing = read_metric(room, address, "/sensor/Breathing%20rate%201%20min%20average",
                                              "/sensor/Breathing%20rate");
            }
            updated.distance = read_metric(room, address, "/sensor/Distance");
            if (updated.distance)
              *updated.distance /= 100.0f;
          }
        }
      }
    }
  }

  if (!wifi::global_wifi_component->is_connected()) {
    updated.connection = Connection::NO_WIFI;
    updated.cause = Cause::WIFI;
  }
  {
    std::lock_guard<std::mutex> guard(lock_);
    if (updated.connection == Connection::ONLINE && online_address.addr != 0)
      room_addresses_[index] = {online_address.addr, now_ms() + 60000};
    if (updated.checked_at == 0)
      updated.checked_at = status_[index].checked_at;
    if (updated.heartbeat_at == 0)
      updated.heartbeat_at = status_[index].heartbeat_at;
    status_[index] = std::move(updated);
  }
  if (!operations_address.empty() && wifi::global_wifi_component->is_connected())
    probe_operations(index, room, operations_address, now_ms());
}

uint32_t RoomMonitor::room_lan_ip(const char *host) {
  std::lock_guard<std::mutex> guard(lock_);
  for (size_t index = 0; index < room_count_; ++index) {
    if (rooms_[index].host == host && now_ms() < room_addresses_[index].expires_at)
      return room_addresses_[index].ip;
  }
  return 0;
}

std::string RoomMonitor::relay_address(size_t index) {
  std::lock_guard<std::mutex> guard(lock_);
  const auto &relay = relay_addresses_[index];
  if (relay.ip == 0 || now_ms() >= relay.expires_at)
    return {};
  const ip4_addr_t address{relay.ip};
  char ip[16];
  std::snprintf(ip, sizeof(ip), IPSTR, IP2STR(&address));
  return ip;
}

std::string RoomMonitor::resolve(const std::string &host) {
  if (!host.ends_with(".local"))
    return host;

  esp_ip4_addr_t address{};
  const auto label = host.substr(0, host.size() - 6);
  if (mdns_query_a(label.c_str(), 800, &address) != ESP_OK)
    return {};
  char ip[16];
  std::snprintf(ip, sizeof(ip), IPSTR, IP2STR(&address));
  return ip;
}

RoomMonitor::Reply RoomMonitor::get(const Room &room, const std::string &address, const char *path) {
  const std::string url = "http://" + address + path;
  esp_http_client_config_t config{};
  config.url = url.c_str();
  config.username = room.username.c_str();
  config.password = room.password.c_str();
  config.auth_type = HTTP_AUTH_TYPE_BASIC;
  config.timeout_ms = 1400;
  config.buffer_size = 640;
  config.disable_auto_redirect = true;

  Reply reply;
  auto client = esp_http_client_init(&config);
  if (client == nullptr)
    return reply;

  if (esp_http_client_open(client, 0) == ESP_OK) {
    if (esp_http_client_fetch_headers(client) >= 0) {
      reply.code = esp_http_client_get_status_code(client);
      if (reply.code == 200) {
        std::array<char, 512> buffer{};
        const int bytes = esp_http_client_read_response(client, buffer.data(), buffer.size());
        if (bytes > 0 && bytes < int(buffer.size()))
          reply.body.assign(buffer.data(), bytes);
      }
    }
    esp_http_client_close(client);
  }
  esp_http_client_cleanup(client);
  return reply;
}

std::string RoomMonitor::read_text(const Room &room, const std::string &address, const char *path) {
  const auto response = get(room, address, path);
  std::string result;
  if (response.code == 200) {
    json::parse_json(response.body, [&](JsonObject body) {
      result = body["state"] | "";
      return true;
    });
  }
  return result;
}

std::optional<float> RoomMonitor::read_metric(const Room &room, const std::string &address, const char *path,
                                              const char *fallback) {
  for (const char *endpoint : {path, fallback}) {
    if (endpoint == nullptr)
      break;
    const auto response = get(room, address, endpoint);
    float value = 0;
    if (response.code == 200 && json::parse_json(response.body, [&](JsonObject body) {
          if (!body["value"].is<float>())
            return false;
          value = body["value"].as<float>();
          return std::isfinite(value) && value > 0;
        }))
      return value;
  }
  return std::nullopt;
}

std::array<RoomMonitor::Status, RoomMonitor::ROOM_COUNT> RoomMonitor::snapshot() {
  std::lock_guard<std::mutex> guard(lock_);
  auto result = status_;
  if (relay_host_.empty())
    return result;
  for (size_t index = 0; index < room_count_; ++index) {
    auto &room_status = result[index];
    if (rooms_[index].host != relay_host_ || room_status.connection == Connection::ONLINE ||
        room_status.connection == Connection::NO_WIFI)
      continue;
    if (now_ms() < relay_expires_at_) {
      const auto direct_cause = room_status.cause;
      room_status = relay_status_;
      if (room_status.cause == Cause::NONE)
        room_status.cause = direct_cause;
      if (!rooms_[index].sleep_readings) {
        room_status.pulse.reset();
        room_status.breathing.reset();
      }
    } else {
      if (relay_status_.checked_at >= room_status.checked_at && relay_status_.checked_at != 0)
        room_status.cause = Cause::RELAY_EXPIRED;
      room_status.checked_at = std::max(room_status.checked_at, relay_status_.checked_at);
      room_status.heartbeat_at = std::max(room_status.heartbeat_at, relay_status_.heartbeat_at);
    }
    break;
  }
  return result;
}

const char *RoomMonitor::label(const Status &status, bool romanian) {
  switch (status.connection) {
    case Connection::ONLINE: return status.occupied ? localized(romanian, "Occupied", "Ocupată")
                                                   : localized(romanian, "Empty", "Liberă");
    case Connection::WAITING: return localized(romanian, "Connecting", "Conectare");
    case Connection::NO_WIFI: return localized(romanian, "No Wi-Fi", "Fără Wi-Fi");
    case Connection::OFFLINE: return localized(romanian, "Offline", "Deconectat");
    case Connection::LOGIN_REQUIRED: return localized(romanian, "Login required", "Autentificare");
    case Connection::UNAVAILABLE: return localized(romanian, "Unavailable", "Indisponibil");
  }
  return localized(romanian, "Unknown", "Necunoscut");
}

const char *RoomMonitor::guidance(Connection connection, bool romanian) {
  switch (connection) {
    case Connection::WAITING: return localized(romanian, "Plug in this sensor and wait a moment.",
                                              "Pornește senzorul și așteaptă puțin.");
    case Connection::NO_WIFI: return localized(romanian, "Power on the kit gateway near the monitor.",
                                              "Pornește routerul lângă monitor.");
    case Connection::OFFLINE: return localized(romanian, "Power this sensor beside the kit gateway.",
                                              "Pornește senzorul lângă router.");
    case Connection::LOGIN_REQUIRED: return localized(romanian, "Check the kit ID on the sensor label.",
                                                     "Verifică ID-ul de pe eticheta senzorului.");
    case Connection::UNAVAILABLE: return localized(romanian, "Restart this sensor and check its radar.",
                                                  "Repornește senzorul și verifică radarul.");
    case Connection::ONLINE: return "";
  }
  return "";
}

void RoomMonitor::load_language() {
  nvs_handle_t handle;
  if (nvs_open("hb_monitor", NVS_READONLY, &handle) != ESP_OK) return;
  uint8_t saved = 0;
  if (nvs_get_u8(handle, "romanian", &saved) == ESP_OK) romanian_ = saved == 1;
  nvs_close(handle);
}

bool RoomMonitor::save_language(bool romanian) {
  std::lock_guard<std::mutex> guard(lock_);
  if (romanian_ == romanian) return true;
  nvs_handle_t handle;
  if (nvs_open("hb_monitor", NVS_READWRITE, &handle) != ESP_OK) return false;
  const bool saved = nvs_set_u8(handle, "romanian", romanian) == ESP_OK && nvs_commit(handle) == ESP_OK;
  nvs_close(handle);
  if (saved) romanian_ = romanian;
  return saved;
}

static void name_key(char (&key)[12], const std::string &kit_id, const std::string &host) {
  std::snprintf(key, sizeof(key), "r%08lx", static_cast<unsigned long>(fnv1a_hash(kit_id + "/" + host)));
}

void RoomMonitor::load_names() {
  nvs_handle_t handle;
  if (nvs_open("hb_names", NVS_READONLY, &handle) != ESP_OK)
    return;
  for (size_t index = 0; index < room_count_; ++index) {
    char key[12], buffer[NAME_BYTES + 1]{};
    size_t length = sizeof(buffer);
    name_key(key, kit_id_, rooms_[index].host);
    if (nvs_get_str(handle, key, buffer, &length) == ESP_OK)
      aliases_[index] = buffer;
  }
  nvs_close(handle);
}

std::string RoomMonitor::room_name(size_t index) {
  std::lock_guard<std::mutex> guard(lock_);
  return aliases_[index].empty() ? rooms_[index].name : aliases_[index];
}

bool RoomMonitor::save_name() {
  const size_t first = draft_name_.find_first_not_of(' ');
  if (first == std::string::npos)
    return false;
  const auto name = draft_name_.substr(first, draft_name_.find_last_not_of(' ') - first + 1);
  if (name == room_name(selected_))
    return true;
  nvs_handle_t handle;
  if (nvs_open("hb_names", NVS_READWRITE, &handle) != ESP_OK)
    return false;
  char key[12];
  name_key(key, kit_id_, rooms_[selected_].host);
  const bool saved = nvs_set_str(handle, key, name.c_str()) == ESP_OK && nvs_commit(handle) == ESP_OK;
  nvs_close(handle);
  if (saved) {
    std::lock_guard<std::mutex> guard(lock_);
    aliases_[selected_] = name;
  }
  return saved;
}

void RoomMonitor::draw_editor(display::Display &screen, display::BaseFont *heading, display::BaseFont *body) {
  const bool ro = romanian_;
  screen.print(12, 18, body, TEAL, localized(ro, "Cancel", "Anulează"));
  screen.printf(160, 26, body, MUTED, display::TextAlign::CENTER,
                localized(ro, "Sensor %u name", "Nume senzor %u"), unsigned(selected_ + 1));
  screen.print(308, 18, body, draft_name_.find_first_not_of(' ') == std::string::npos ? MUTED : TEAL,
               display::TextAlign::TOP_RIGHT, localized(ro, "Save", "Salvează"));
  screen.start_clipping(12, 43, 309, 78);
  screen.print(12, 46, heading, save_error_ ? AMBER : INK,
               save_error_ ? localized(ro, "Could not save. Try again.", "Salvarea a eșuat. Reîncearcă.") : draft_name_.c_str());
  screen.end_clipping();

  for (int row = 0; row < 4; ++row) {
    for (int col = 0; col < 10; ++col) {
      const char key = KEY_ROWS[row][col];
      char glyph[] = {char(shift_ && key >= 'a' && key <= 'z' ? key - 'a' + 'A' : key), 0};
      const char *caption = glyph;
      if (key == ' ') caption = "Sp";
      if (key == '<') caption = localized(ro, "Del", "Șterg");
      if (key == '^') caption = "Aa";
      const int x = col * KEY_WIDTH, y = KEY_TOP + row * KEY_HEIGHT;
      fill_rounded(screen, x + 1, y + 2, KEY_WIDTH - 2, KEY_HEIGHT - 4, 6, key == '^' && shift_ ? MINT : CARD);
      screen.print(x + KEY_WIDTH / 2, y + KEY_HEIGHT / 2, body, INK, display::TextAlign::CENTER, caption);
    }
  }
}

bool RoomMonitor::edit_key() {
  if (touch_travel_ >= SWIPE_TRAVEL || (touch_y_ < 44 && touch_x_ < 76)) {
    editing_ = false;
    return true;
  }
  if (touch_travel_ > TAP_TRAVEL) return false;
  save_error_ = false;
  if (touch_y_ < 44 && touch_x_ >= 242) {
    if (draft_name_.find_first_not_of(' ') != std::string::npos) {
      save_error_ = !save_name();
      editing_ = save_error_;
    }
    return true;
  }
  if (touch_x_ < 0 || touch_x_ >= 320 || touch_y_ < KEY_TOP || touch_y_ >= 240) return false;
  char key = KEY_ROWS[(touch_y_ - KEY_TOP) / KEY_HEIGHT][touch_x_ / KEY_WIDTH];
  if (key == '^') {
    shift_ = !shift_;
  } else if (key == '<') {
    if (!draft_name_.empty()) {
      size_t pos = draft_name_.size() - 1;
      while (pos && (uint8_t(draft_name_[pos]) & 0xc0) == 0x80) --pos;
      draft_name_.erase(pos);
    }
  } else if (draft_name_.size() < NAME_BYTES) {
    if (shift_ && key >= 'a' && key <= 'z') key += 'A' - 'a';
    draft_name_ += key;
    shift_ = false;
  }
  return true;
}

std::string RoomMonitor::check_in(const Status &status, uint64_t now, bool romanian) {
  if (status.checked_at == 0)
    return localized(romanian, "No check-in yet", "Niciun răspuns");

  const auto seconds = (now - status.checked_at) / 1000;
  if (seconds < 5)
    return localized(romanian, "Just now", "Chiar acum");
  if (romanian) {
    if (seconds < 60) return "Acum " + std::to_string(seconds) + " s";
    if (seconds < 3600) return "Acum " + std::to_string(seconds / 60) + " min";
    return "Acum " + std::to_string(seconds / 3600) + " h";
  }
  if (seconds < 60)
    return std::to_string(seconds) + " sec ago";
  if (seconds < 3600)
    return std::to_string(seconds / 60) + " min ago";
  return std::to_string(seconds / 3600) + " hr ago";
}

void RoomMonitor::draw_diagnostics(display::Display &screen, display::BaseFont *heading, display::BaseFont *body) {
  const size_t room = selected_;
  const bool ro = romanian_;
  const auto status = snapshot()[room];
  const auto name = room_name(room);
  const auto current = now_ms();
  std::string build;
  uint64_t radar = 0;
  int signal = 0;
  {
    std::lock_guard<std::mutex> guard(lock_);
    build = operations_->firmware[room].build.data();
    radar = operations_->radar_at[room];
    signal = operations_->rssi[room];
    if (status.relay) {
      signal = 0;
      radar = 0;
      for (const auto &relay : operations_->relays) {
        if (relay.name && std::strcmp(relay.name, status.relay) == 0) {
          if (relay.heartbeat_age < 20000)
            signal = relay.rssi;
          if (relay.radar_age != UINT32_MAX && current > relay.radar_age)
            radar = current - relay.radar_age;
        }
      }
    }
  }
  screen.filled_rectangle(0, 0, 320, BACK_HEIGHT - 1, CARD);
  screen.horizontal_line(0, BACK_HEIGHT - 1, 320, BORDER);
  screen.print(12, 17, body, TEAL, localized(ro, "‹ Back to room", "‹ Înapoi la cameră"));
  screen.start_clipping(12, 54, 308, 83);
  screen.print(12, 54, heading, INK, (ro ? translated_room_name(name) : name).c_str());
  screen.end_clipping();
  const auto row = [&](int y, const char *label, const char *value) {
    screen.print(12, y, body, MUTED, label);
    screen.print(308, y, body, INK, display::TextAlign::TOP_RIGHT, value);
  };
  row(93, localized(ro, "Connection", "Conexiune"), status.relay ? status.relay :
      status.connection == Connection::ONLINE ? "Wi-Fi" : label(status, ro));
  row(116, localized(ro, "Last check-in", "Ultimul răspuns"), check_in(status, current, ro).c_str());
  char formatted[32];
  if (radar > 0 && current >= radar) std::snprintf(formatted, sizeof(formatted), "%lu s", (unsigned long)((current-radar)/1000));
  else std::snprintf(formatted, sizeof(formatted), "—");
  row(139, localized(ro, "Radar reading", "Citire radar"), formatted);
  if (signal) std::snprintf(formatted, sizeof(formatted), "%d dBm", signal);
  else std::snprintf(formatted, sizeof(formatted), "—");
  row(162, localized(ro, "Wi-Fi signal", "Semnal Wi-Fi"), formatted);
  screen.print(12, 185, body, MUTED, localized(ro, "Firmware", "Firmware"));
  screen.start_clipping(12, 203, 308, 223);
  screen.print(12, 205, body, INK, build.empty() ? "—" : build.c_str());
  screen.end_clipping();
}

void RoomMonitor::draw(display::Display &screen, display::BaseFont *heading, display::BaseFont *body,
                       display::BaseFont *number, display::BaseImage *logo) {
  const auto latest = snapshot();
  const auto now = now_ms();
  const bool ro = romanian_;
  screen.fill(BACKGROUND);
  if (editing_) {
    draw_editor(screen, heading, body);
    return;
  }
  if (selected_ >= 0 && diagnostics_) {
    draw_diagnostics(screen, heading, body);
    return;
  }
  if (selected_ >= 0) {
    const auto &current = latest[selected_];
    const bool online = current.connection == Connection::ONLINE;
    const Color accent = online ? (current.occupied ? TEAL : BLUE) : AMBER;
    const Color tint = online ? (current.occupied ? MINT : MIST) : SAND;
    screen.filled_rectangle(0, 0, 320, BACK_HEIGHT - 1, CARD);
    screen.horizontal_line(0, BACK_HEIGHT - 1, 320, BORDER);
    screen.line(21, 17, 15, 23, TEAL);
    screen.line(15, 23, 21, 29, TEAL);
    screen.print(30, 24, body, TEAL, display::TextAlign::CENTER_LEFT, localized(ro, "All rooms", "Toate camerele"));
    screen.print(192, 24, body, MUTED, display::TextAlign::CENTER, localized(ro, "Swipe sideways", "Glisează lateral"));
    screen.image(280, 9, logo);
    screen.start_clipping(12, 52, kit_id_.empty() ? 307 : 237, 80);
    const auto name = room_name(selected_);
    screen.print(12, 54, heading, INK, (ro ? translated_room_name(name) : name).c_str());
    screen.end_clipping();
    if (!kit_id_.empty()) {
      fill_rounded(screen, 242, 50, 66, 29, 10, MINT);
      screen.print(275, 64, body, TEAL, display::TextAlign::CENTER, localized(ro, "Rename", "Redenumire"));
    }
    fill_rounded(screen, 12, 83, 98, 23, 10, tint);
    screen.filled_circle(22, 94, 3, accent);
    screen.print(30, 87, body, accent, label(current, ro));
    screen.start_clipping(119, 82, 308, 108);
    screen.print(119, 87, body, MUTED, (ro ? translated_summary(current.summary) : current.summary).c_str());
    screen.end_clipping();

    if (!kit_id_.empty() && !online) {
      fill_rounded(screen, 12, 113, 296, 88, 12, SAND);
      screen.printf(23, 122, body, AMBER, localized(ro, "Sensor %u", "Senzor %u"), unsigned(selected_ + 1));
      screen.print(23, 149, body, INK, guidance(current.connection, ro));
      screen.print(23, 175, body, MUTED, localized(ro, "The monitor checks again automatically.", "Monitorul va verifica din nou automat."));
      screen.print(12, 218, body, MUTED, check_in(current, now, ro).c_str());
      return;
    }

    const auto metric = [&](int x, const char *name, const std::optional<float> &value, int decimals,
                            const char *unit, Color color) {
      fill_rounded(screen, x, 114, 94, 77, 12, BORDER);
      fill_rounded(screen, x + 1, 115, 92, 75, 11, CARD);
      screen.print(x + 11, 123, body, color, name);
      if (value)
        screen.printf(x + 11, 138, number, INK, "%.*f", decimals, *value);
      else
        screen.print(x + 11, 138, number, MUTED, "-");
      screen.print(x + 11, 169, body, MUTED, unit);
    };
    if (rooms_[selected_].sleep_readings) {
      metric(12, localized(ro, "Pulse", "Puls"), current.pulse, 0, localized(ro, "bpm", "bătăi/min"), PULSE);
      metric(113, localized(ro, "Breathing", "Respirație"), current.breathing, 0,
             localized(ro, "breaths/min", "resp./min"), BREATH);
    }
    metric(214, localized(ro, "Distance", "Distanță"), current.distance, 1, localized(ro, "metres", "metri"), DISTANCE);

    screen.print(12, 199, body, MUTED, localized(ro, "Last seen", "Ultima prezență"));
    screen.print(308, 199, body, INK, display::TextAlign::TOP_RIGHT,
                 current.last_seen.empty() ? "-" : (ro ? translated_last_seen(current.last_seen) : current.last_seen).c_str());
    if (current.relay != nullptr)
      screen.printf(12, 218, body, operations_ ? TEAL : MUTED, "ESP-NOW · %s", current.relay);
    else
      screen.print(12, 218, body, operations_ ? TEAL : MUTED,
                   operations_ ? localized(ro, "Diagnostics ›", "Diagnostic ›") :
                                 localized(ro, "Last check-in", "Ultimul răspuns"));
    screen.print(308, 218, body, INK, display::TextAlign::TOP_RIGHT, check_in(current, now, ro).c_str());
    return;
  }

  unsigned online = 0;
  for (size_t i = 0; i < room_count_; ++i)
    online += latest[i].connection == Connection::ONLINE;
  const bool all_online = online == room_count_;
  screen.image(12, 11, logo);
  screen.print(48, 12, heading, INK, "Hearthbeat");
  fill_rounded(screen, 196, 10, 112, 25, 10, all_online ? MINT : SAND);
  screen.filled_circle(207, 22, 3, all_online ? TEAL : AMBER);
  screen.printf(216, 14, body, all_online ? TEAL : AMBER, localized(ro, "%u of %u online", "%u / %u active"),
                online, unsigned(room_count_));

  for (size_t index = 0; index < room_count_; ++index) {
    const auto &current = latest[index];
    const bool connected = current.connection == Connection::ONLINE;
    const Color accent = connected ? (current.occupied ? TEAL : BLUE) : AMBER;
    const int x = CARD_LEFT + int(index % 2) * CARD_STEP_X;
    const int y = CARD_TOP + int(index / 2) * CARD_STEP_Y;
    fill_rounded(screen, x, y, CARD_WIDTH, CARD_HEIGHT, 12, BORDER);
    fill_rounded(screen, x + 1, y + 1, CARD_WIDTH - 2, CARD_HEIGHT - 2, 11, CARD);
    screen.start_clipping(x + 12, y + 6, x + 140, y + 31);
    const auto name = room_name(index);
    screen.print(x + 12, y + 9, heading, INK, (ro ? translated_room_name(name) : name).c_str());
    screen.end_clipping();
    screen.filled_circle(x + 15, y + 43, 3, accent);
    screen.print(x + 24, y + 34, body, accent, label(current, ro));
    screen.print(x + 12, y + 56, body, MUTED, check_in(current, now, ro).c_str());
  }
  screen.print(160, 232, body, MUTED, display::TextAlign::CENTER,
               localized(ro, "Swipe up or tap for Română", "Glisează în jos sau atinge pentru engleză"));
}

void RoomMonitor::begin_touch(int x, int y) {
  touching_ = true;
  touch_x_ = x;
  touch_y_ = y;
  touch_travel_ = 0;
  vertical_travel_ = 0;
  language_swipe_.reset();
}

void RoomMonitor::move_touch(int x, int y) {
  if (!touching_) return;
  const int dx = x - touch_x_, dy = y - touch_y_;
  const int vertical = std::abs(dy);
  touch_travel_ = std::max({touch_travel_, std::abs(dx), vertical});
  // Keep the gesture even if the final sample jumps back as pressure drops on release.
  if (const auto language = language_for_swipe(dx, dy); language && vertical > vertical_travel_) {
    vertical_travel_ = vertical;
    language_swipe_ = language;
  }
}

bool RoomMonitor::end_touch() {
  if (!touching_)
    return false;
  touching_ = false;

  if (editing_)
    return edit_key();
  if (language_swipe_) {
    const bool romanian = *language_swipe_;
    const bool changed = romanian_ != romanian && save_language(romanian);
    ESP_LOGI(TAG, "Language swipe %s (%d px), language %s", romanian ? "up" : "down", vertical_travel_,
             romanian_ ? "ro" : "en");
    return changed;
  }
  if (selected_ < 0 && touch_y_ >= LANGUAGE_HINT_TOP && touch_travel_ <= TAP_TRAVEL)
    return save_language(!romanian_);
  if (!kit_id_.empty() && selected_ >= 0 && touch_travel_ <= TAP_TRAVEL &&
      touch_x_ >= 236 && touch_y_ >= 49 && touch_y_ < 82) {
    draft_name_ = room_name(selected_);
    editing_ = true;
    shift_ = false;
    save_error_ = false;
    return true;
  }
  if (diagnostics_) {
    if (touch_travel_ >= SWIPE_TRAVEL || back_area(touch_x_, touch_y_)) {
      diagnostics_ = false;
      return true;
    }
    return false;
  }
  if (operations_ && selected_ >= 0 && touch_travel_ <= TAP_TRAVEL && touch_x_ < 195 && touch_y_ >= 213) {
    diagnostics_ = true;
    return true;
  }
  const int next = navigate(selected_, touch_x_, touch_y_, touch_travel_);
  ESP_LOGI(TAG, "Touch released at origin (%d, %d), travelled %d px", touch_x_, touch_y_, touch_travel_);
  if (next == selected_ || next >= int(room_count_))
    return false;
  selected_ = next;
  if (next < 0)
    ESP_LOGI(TAG, "%s opened All rooms", touch_travel_ >= SWIPE_TRAVEL ? "Swipe" : "Tap");
  else
    ESP_LOGI(TAG, "Tap opened room %d", next + 1);
  return true;
}

bool RoomMonitor::canHandle(AsyncWebServerRequest *request) const {
  char path[AsyncWebServerRequest::URL_BUF_SIZE];
  const auto url = request->url_to(path);
  if (request->method() == HTTP_POST)
    return url == "/rooms/language" || (operations_ && url == "/rooms/clock");
  return request->method() == HTTP_GET && (url == "/rooms" || url == "/rooms/data" || url == "/rooms/logo.svg" ||
      (operations_ && (url == "/rooms/operations" || url == "/rooms/history")));
}

void RoomMonitor::handleRequest(AsyncWebServerRequest *request) {
  char path[AsyncWebServerRequest::URL_BUF_SIZE];
  const auto url = request->url_to(path);
  if (url == "/rooms") {
    request->send(200, "text/html; charset=utf-8", ROOM_MONITOR_PAGE);
    return;
  }
  if (url == "/rooms/operations") {
    read_operations(request);
    return;
  }
  if (url == "/rooms/history") {
    read_history(request);
    return;
  }
  if (url == "/rooms/logo.svg") {
    request->send(200, "image/svg+xml", logo_);
    return;
  }
  if (url == "/rooms/language" || url == "/rooms/clock") {
    if (request->get_header("X-Hearthbeat-Setup").value_or("") != "1" ||
        request->get_header("Sec-Fetch-Site").value_or("") == "cross-site") {
      request->send(409);
      return;
    }
    if (url == "/rooms/clock") {
      set_history_clock(request);
      return;
    }
    const auto language = request->arg("language");
    if (language != "en" && language != "ro") {
      request->send(409);
      return;
    }
    request->send(save_language(language == "ro") ? 200 : 500);
    return;
  }

  send_room_data(request);
}

void RoomMonitor::send_room_data(AsyncWebServerRequest *request) {
  const auto latest = snapshot();
  const auto now = now_ms();
  const bool ro = romanian_;
  const auto data = json::build_json([&](JsonObject root) {
    if (!kit_id_.empty()) root["kitId"] = kit_id_;
    root["language"] = ro ? "ro" : "en";
    if (operations_) root["operations"] = true;
    auto rooms = root["rooms"].to<JsonArray>();
    for (size_t index = 0; index < room_count_; ++index) {
      const auto &current = latest[index];
      auto room = rooms.add<JsonObject>();
      const auto name = room_name(index);
      room["name"] = name;
      if (!kit_id_.empty() && current.connection != Connection::ONLINE)
        room["help"] = guidance(current.connection);
      room["sleepReadings"] = rooms_[index].sleep_readings;
      room["online"] = current.connection == Connection::ONLINE;
      room["occupied"] = current.connection == Connection::ONLINE && current.occupied;
      room["status"] = label(current);
      if (rooms_[index].host == relay_host_) {
        room["transport"] = current.relay != nullptr ? "esp-now" :
                            current.connection == Connection::ONLINE ? "wifi" : "unavailable";
        if (current.relay != nullptr)
          room["relay"] = current.relay;
      }
      room["checkIn"] = check_in(current, now);
      room["summary"] = current.summary;
      room["lastSeen"] = current.last_seen;
      if (ro) {
        auto translated = room["display"].to<JsonObject>();
        translated["name"] = translated_room_name(name);
        translated["status"] = label(current, true);
        translated["checkIn"] = check_in(current, now, true);
        translated["summary"] = translated_summary(current.summary);
        translated["lastSeen"] = translated_last_seen(current.last_seen);
        if (!kit_id_.empty() && current.connection != Connection::ONLINE)
          translated["help"] = guidance(current.connection, true);
      }
      const auto add_metric = [&](const char *name, const std::optional<float> &value) {
        if (value)
          room[name] = *value;
        else
          room[name] = nullptr;
      };
      add_metric("pulse", current.pulse);
      add_metric("breathing", current.breathing);
      add_metric("distance", current.distance);
    }
  });
  request->send(200, "application/json; charset=utf-8", data.c_str());
}

}  // namespace esphome::hearthbeat_room_monitor
