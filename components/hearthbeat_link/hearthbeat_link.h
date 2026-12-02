#pragma once

#include <array>
#include <cmath>
#include <optional>
#include <cstdint>
#include <vector>

#include <esp_now.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <lwip/sockets.h>
#include <mbedtls/ccm.h>

#include "esphome/core/automation.h"
#include "esphome/core/component.h"

namespace esphome::hearthbeat_link {

using Mac = std::array<uint8_t, ESP_NOW_ETH_ALEN>;
using Key = std::array<uint8_t, 32>;
using Token = std::array<uint8_t, 12>;

enum class Role { BEDROOM, RELAY, MONITOR };

inline constexpr uint32_t SAMPLE_TTL_MS = 20000;
inline constexpr uint32_t UNKNOWN_AGE = UINT32_MAX;

struct SourceInfo {
  uint32_t radar_age_ms{UNKNOWN_AGE};
  uint32_t build_hash{0};
  uint32_t build_time{0};
};

struct RelayHealth {
  uint32_t heartbeat_age_ms{UNKNOWN_AGE};
  uint32_t sample_age_ms{UNKNOWN_AGE};
  SourceInfo source;
  int rssi{0};
};

struct Sample {
  bool presence_known{false};
  bool occupied{false};
  float pulse{NAN};
  float breathing{NAN};
  float distance_cm{NAN};
  std::array<char, 49> summary{};
  std::array<char, 33> last_seen{};
  uint32_t age_ms{0};
  size_t relay_index{0};
  uint32_t relay_ip{0};
};

class Link final : public Component {
 public:
  Link(Role role, Key key) : role_(role), key_(key) {}
  void set_bedroom_mac(Mac mac) { bedroom_ = mac; }
  void set_monitor_mac(Mac mac) { monitor_ = mac; }
  void add_relay(Mac mac) { relays_.push_back({mac}); }
  void set_relay_ip(size_t index, uint32_t ip) { relays_.at(index).ip = ip; }
  void set_local_sample(const Sample &sample) { local_ = sample; }
  void set_source_info(const SourceInfo &info) { source_info_ = info; }
  RelayHealth relay_health(size_t index) const;
  void add_sample_callback(std::function<void(Sample)> callback) { callbacks_.add(std::move(callback)); }
  void setup() override;
  void loop() override;
  float get_setup_priority() const override { return setup_priority::LATE; }

 private:
  enum class Kind : uint8_t { PROBE = 1, OFFER, SAMPLE, ACK, PANEL_POLL, PANEL_SAMPLE, SOURCE_INFO, PANEL_HEALTH };
  enum class Phase { IDLE, PROBING, AWAITING_ACK };

  static constexpr size_t AUTH_TAG_BYTES = 16;
  static constexpr size_t SAMPLE_BYTES = 99;
  static constexpr size_t HEALTH_BYTES = 20;
  static constexpr size_t MAX_BODY = 1 + Token{}.size() + SAMPLE_BYTES;
  static constexpr size_t MAX_PACKET = Token{}.size() + MAX_BODY + AUTH_TAG_BYTES;
  static_assert(MAX_PACKET <= ESP_NOW_MAX_DATA_LEN);
  static constexpr size_t QUEUE_SIZE = 6;

  struct Frame {
    Mac from;
    uint8_t size;
    std::array<uint8_t, MAX_PACKET> bytes;
  };
  struct Peer {
    Mac mac;
    Token offer{};
    bool offered{false};
    uint32_t ip{0};
    uint32_t last_reply{0};
    bool has_reply{false};
    bool health_this_round{false};
    RelayHealth health;
  };

  static void receive(const esp_now_recv_info_t *info, const uint8_t *bytes, int size);
  static Token new_token();
  static void encode_sample(const Sample &sample, uint8_t *body);
  static bool decode_sample(const uint8_t *body, Sample &sample);
  bool allowed(const Mac &from) const;
  bool add_peer(const Mac &peer);
  bool send(const Mac &to, Kind kind, const Token &challenge, const uint8_t *payload = nullptr, size_t size = 0,
            const sockaddr_in *address = nullptr);
  void open_lan();
  void receive_lan(uint32_t now);
  bool send_lan(const Mac &to, const uint8_t *bytes, size_t size, const sockaddr_in *address);
  void handle(const Frame &frame, uint32_t now, const sockaddr_in *address = nullptr);
  void tick(uint32_t now);
  void try_relay(uint32_t now);
  void poll_relay(const Peer &peer);
  void send_health(const Mac &to, const Token &token, uint32_t now, const sockaddr_in *address);

  Role role_;
  Key key_;
  Mac local_mac_{};
  Mac bedroom_{};
  Mac monitor_{};
  std::vector<Peer> relays_;
  Sample local_;
  Sample forwarded_;
  SourceInfo source_info_;
  bool source_info_received_{false};
  uint32_t forwarded_at_{0};
  bool have_forwarded_{false};

  Phase phase_{Phase::IDLE};
  Token challenge_{};
  Token incoming_offer_{};
  bool offer_pending_{false};
  uint32_t offer_at_{0};
  uint32_t round_at_{0};
  uint32_t sent_at_{0};
  size_t probe_index_{0};
  size_t candidate_{0};
  bool round_started_{false};
  std::optional<uint32_t> best_panel_age_;
  CallbackManager<void(Sample)> callbacks_;
  mbedtls_ccm_context crypto_{};
  int lan_socket_{-1};
  uint32_t last_lan_attempt_{0};
  uint32_t last_lan_receive_{0};
  StaticQueue_t queue_state_{};
  alignas(Frame) std::array<uint8_t, QUEUE_SIZE * sizeof(Frame)> queue_storage_{};
  QueueHandle_t queue_{nullptr};
};

class SampleTrigger final : public Trigger<Sample> {
 public:
  explicit SampleTrigger(Link *link) {
    link->add_sample_callback([this](Sample sample) { this->trigger(sample); });
  }
};

}  // namespace esphome::hearthbeat_link
