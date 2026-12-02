#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "esphome/components/display/display.h"
#include "esphome/components/web_server_base/web_server_base.h"
#include "esphome/core/component.h"
#include "room_monitor_history.h"

namespace esphome::hearthbeat_room_monitor {

class RoomMonitor final : public Component, public AsyncWebHandler {
 public:
  void set_room(unsigned index, const char *name, const char *host, const char *username,
                const char *password, bool sleep_readings);
  void set_relay_host(const char *host) { relay_host_ = host; }
  uint32_t room_lan_ip(const char *host);
  void set_relay_sample(const char *relay, const char *relay_host, uint32_t relay_ip, bool presence_known,
                        bool occupied, float pulse, float breathing, float distance_cm,
                        const char *summary, const char *last_seen, uint32_t age_ms, uint32_t ttl_ms);
  void set_logo(const char *logo) { logo_ = logo; }
  void set_kit_id(const char *id) { kit_id_ = id; }
  void setup() override;
  void set_operations(bool enabled, bool vital_history);
  using AlertSender = std::function<bool(const std::string &, bool, std::function<void(int)>)>;
  void set_alert_sender(AlertSender sender);
  void update_operations();
  void note_relay(size_t index, const char *name, uint32_t heartbeat_age, uint32_t sample_age, uint32_t radar_age,
                  uint32_t build_hash, uint32_t build_time, int rssi);
  float get_setup_priority() const override { return setup_priority::LATE; }
  void draw(display::Display &screen, display::BaseFont *heading, display::BaseFont *body,
            display::BaseFont *number, display::BaseImage *logo);
  void begin_touch(int x, int y);
  void move_touch(int x, int y);
  bool end_touch();

  bool canHandle(AsyncWebServerRequest *request) const override;
  void handleRequest(AsyncWebServerRequest *request) override;

 private:
  static constexpr size_t ROOM_COUNT = 4;
  enum class Connection { WAITING, ONLINE, OFFLINE, LOGIN_REQUIRED, UNAVAILABLE, NO_WIFI };

  struct Room {
    std::string name;
    std::string host;
    std::string username;
    std::string password;
    bool sleep_readings;
  };

  enum class Cause : uint8_t { NONE, DNS, HTTP, LOGIN, RADAR, WIFI, RELAY_EXPIRED, RELAY_SWITCH };

  struct Status {
    Connection connection{Connection::WAITING};
    bool occupied{false};
    Cause cause{Cause::NONE};
    uint64_t checked_at{0};
    uint64_t heartbeat_at{0};
    const char *relay{nullptr};
    std::string summary;
    std::string last_seen;
    std::optional<float> pulse;
    std::optional<float> breathing;
    std::optional<float> distance;
  };

  struct CachedAddress {
    uint32_t ip{0};
    uint64_t expires_at{0};
  };

  struct Firmware {
    uint32_t fingerprint{0};
    uint32_t change_seen{0};
    std::array<char, 112> build{};
  };

  struct RelayHealth {
    const char *name{nullptr};
    uint32_t heartbeat_age{UINT32_MAX};
    uint32_t sample_age{UINT32_MAX};
    uint32_t radar_age{UINT32_MAX};
    uint32_t build_hash{0};
    uint32_t build_time{0};
    int rssi{0};
  };

  struct Change {
    uint32_t time{0};
    const char *path{nullptr};
    Cause cause{Cause::NONE};
    uint8_t room{0};
  };

  struct Operations {
    static constexpr size_t EVENTS = 16;
    std::unique_ptr<RoomHistory::Vitals> vitals;
    bool firmware_dirty{false};
    bool history_dirty{false};
    uint32_t last_history_save{0};
    size_t change_count{0};
    std::array<Change, EVENTS> changes{};
    RoomHistory history;
    std::array<Firmware, ROOM_COUNT + 1> firmware{};
    std::array<RelayHealth, 3> relays{};
    std::array<OutageAlert, ROOM_COUNT> alerts{};
    std::array<uint64_t, ROOM_COUNT> last_probe{};
    std::array<uint8_t, ROOM_COUNT> next_probe{};
    std::array<uint64_t, ROOM_COUNT> radar_at{};
    std::array<int, ROOM_COUNT> rssi{};
    std::array<const char *, ROOM_COUNT> last_path{};
    std::array<Cause, ROOM_COUNT> last_cause{};
    AlertSender send_alert;
    std::array<uint64_t, ROOM_COUNT> retry_alert_at{};
    std::atomic<int> alert_result{INT32_MIN};
    std::atomic<uint32_t> clock_epoch_base{0};
    std::atomic<int> last_alert_result{0};
    std::optional<size_t> pending_alert_room;
    OutageAlert::Event pending_alert_kind{OutageAlert::Event::NONE};
  };

  struct Reply {
    int code{0};
    std::string body;
  };

  static void worker_entry(void *context);
  void poll();
  void poll_room(size_t index);
  static std::string resolve(const std::string &host);
  std::string relay_address(size_t index);
  static Reply get(const Room &room, const std::string &address, const char *path);
  static std::string read_text(const Room &room, const std::string &address, const char *path);
  static std::optional<float> read_metric(const Room &room, const std::string &address, const char *path,
                                          const char *fallback = nullptr);
  static const char *label(const Status &status, bool romanian = false);
  static const char *guidance(Connection connection, bool romanian = false);
  void load_language();
  bool save_language(bool romanian);
  std::string room_name(size_t index);
  void load_names();
  bool save_name();
  bool edit_key();
  void draw_editor(display::Display &screen, display::BaseFont *heading, display::BaseFont *body);
  static std::string check_in(const Status &status, uint64_t now, bool romanian = false);
  std::array<Status, ROOM_COUNT> snapshot();
  void probe_operations(size_t index, const Room &room, const std::string &address, uint64_t now);
  void record_firmware(size_t index, const std::string &build, uint32_t epoch);
  void load_operations();
  void persist_operations(uint32_t epoch);
  void read_operations(AsyncWebServerRequest *request);
  void read_history(AsyncWebServerRequest *request);
  void set_history_clock(AsyncWebServerRequest *request);
  uint32_t wall_time() const;
  void send_room_data(AsyncWebServerRequest *request);
  static const char *cause_name(Cause cause);
  static const char *path_name(const Status &status);
  void draw_diagnostics(display::Display &screen, display::BaseFont *heading, display::BaseFont *body);

  std::array<Room, ROOM_COUNT> rooms_{};
  std::array<Status, ROOM_COUNT> status_{};
  std::mutex lock_;
  std::unique_ptr<Operations> operations_;
  std::string relay_host_;
  Status relay_status_;
  std::array<CachedAddress, ROOM_COUNT> relay_addresses_{};
  std::array<CachedAddress, ROOM_COUNT> room_addresses_{};
  uint64_t relay_expires_at_{0};
  std::atomic<bool> romanian_{false};
  size_t room_count_{0};
  std::string kit_id_;
  std::array<std::string, ROOM_COUNT> aliases_{};
  std::string draft_name_;
  bool editing_{false};
  bool shift_{false};
  bool save_error_{false};
  int selected_{-1};
  bool diagnostics_{false};
  bool touching_{false};
  int touch_x_{0};
  int touch_y_{0};
  int touch_travel_{0};
  int vertical_travel_{0};
  std::optional<bool> language_swipe_;
  const char *logo_{nullptr};
};

}  // namespace esphome::hearthbeat_room_monitor
