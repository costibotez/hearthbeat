#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

#include "esphome/components/display/display.h"
#include "esphome/components/web_server_base/web_server_base.h"
#include "esphome/core/component.h"

namespace esphome::hearthbeat_room_monitor {

class RoomMonitor final : public Component, public AsyncWebHandler {
 public:
  void set_room(unsigned index, const char *name, const char *host, const char *username,
                const char *password, bool sleep_readings);
  void set_logo(const char *logo) { logo_ = logo; }
  void set_kit_id(const char *id) { kit_id_ = id; }
  void setup() override;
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

  struct Status {
    Connection connection{Connection::WAITING};
    bool occupied{false};
    uint64_t checked_at{0};
    std::string summary;
    std::string last_seen;
    std::optional<float> pulse;
    std::optional<float> breathing;
    std::optional<float> distance;
  };

  struct Reply {
    int code{0};
    std::string body;
  };

  static void worker_entry(void *context);
  void poll();
  void poll_room(size_t index);
  static std::string resolve(const std::string &host);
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

  std::array<Room, ROOM_COUNT> rooms_{};
  std::array<Status, ROOM_COUNT> status_{};
  std::mutex lock_;
  std::atomic<bool> romanian_{false};
  size_t room_count_{0};
  std::string kit_id_;
  std::array<std::string, ROOM_COUNT> aliases_{};
  std::string draft_name_;
  bool editing_{false};
  bool shift_{false};
  bool save_error_{false};
  int selected_{-1};
  bool touching_{false};
  int touch_x_{0};
  int touch_y_{0};
  int touch_travel_{0};
  int vertical_travel_{0};
  std::optional<bool> language_swipe_;
  const char *logo_{nullptr};
};

}  // namespace esphome::hearthbeat_room_monitor
