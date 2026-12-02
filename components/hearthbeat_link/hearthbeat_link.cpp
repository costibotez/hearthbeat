#include "hearthbeat_link.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <esp_random.h>
#include <fcntl.h>
#include <esp_wifi.h>

#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/application.h"
#include "esphome/core/log.h"

namespace esphome::hearthbeat_link {
namespace {

constexpr char TAG[] = "hearthbeat_link";
constexpr uint8_t WIRE_VERSION = 1;
constexpr uint32_t PERIOD_MS = 5000;
constexpr uint32_t PROBE_SPACING_MS = 100;
constexpr uint32_t DISCOVERY_MS = 650;
constexpr uint32_t ACK_MS = 450;
constexpr uint32_t OFFER_TTL_MS = 2500;
constexpr uint32_t PANEL_RESPONSE_MS = 2800;
constexpr uint16_t RELAY_LAN_PORT = 42152;
Link *receiver = nullptr;

bool wifi_connected() { return wifi::global_wifi_component->is_connected(); }

uint32_t elapsed_age(uint32_t age, uint32_t elapsed) {
  return age >= UNKNOWN_AGE - elapsed ? UNKNOWN_AGE : age + elapsed;
}

std::array<uint8_t, 13> associated_data(const Mac &from, const Mac &to) {
  std::array<uint8_t, 13> aad{WIRE_VERSION};
  std::copy(from.begin(), from.end(), aad.begin() + 1);
  std::copy(to.begin(), to.end(), aad.begin() + 1 + from.size());
  return aad;
}

void write_u32(uint8_t *dst, uint32_t v) {
  for (size_t i = 0; i < 4; ++i)
    dst[i] = v >> (i * 8);
}

uint32_t read_u32(const uint8_t *src) {
  uint32_t v = 0;
  for (size_t i = 0; i < 4; ++i)
    v |= uint32_t(src[i]) << (i * 8);
  return v;
}

void write_metric(uint8_t *dst, float value) {
  uint32_t bits;
  static_assert(sizeof(bits) == sizeof(value));
  std::memcpy(&bits, &value, sizeof(bits));
  write_u32(dst, bits);
}

float read_metric(const uint8_t *src) {
  uint32_t bits = read_u32(src);
  float value;
  std::memcpy(&value, &bits, sizeof(value));
  return std::isfinite(value) && value >= 0 ? value : NAN;
}

}  // namespace

Token Link::new_token() {
  Token token;
  esp_fill_random(token.data(), token.size());
  return token;
}

void Link::encode_sample(const Sample &sample, uint8_t *body) {
  body[0] = (sample.presence_known ? 1 : 0) | (sample.occupied ? 2 : 0);
  write_metric(body + 1, sample.pulse);
  write_metric(body + 5, sample.breathing);
  write_metric(body + 9, sample.distance_cm);
  write_u32(body + 13, sample.age_ms);
  std::memcpy(body + 17, sample.summary.data(), sample.summary.size());
  std::memcpy(body + 17 + sample.summary.size(), sample.last_seen.data(), sample.last_seen.size());
}

bool Link::decode_sample(const uint8_t *body, Sample &sample) {
  if (body[0] > 3)
    return false;
  sample.presence_known = (body[0] & 1) != 0;
  sample.occupied = (body[0] & 2) != 0;
  sample.pulse = read_metric(body + 1);
  sample.breathing = read_metric(body + 5);
  sample.distance_cm = read_metric(body + 9);
  sample.age_ms = read_u32(body + 13);
  std::memcpy(sample.summary.data(), body + 17, sample.summary.size() - 1);
  std::memcpy(sample.last_seen.data(), body + 17 + sample.summary.size(), sample.last_seen.size() - 1);
  return sample.age_ms < SAMPLE_TTL_MS;
}

bool Link::allowed(const Mac &from) const {
  if (role_ == Role::RELAY)
    return from == bedroom_ || (monitor_ != Mac{} && from == monitor_);
  return std::any_of(relays_.begin(), relays_.end(), [&](const Peer &peer) { return peer.mac == from; });
}

bool Link::add_peer(const Mac &mac) {
  if (mac == local_mac_)
    return false;
  esp_now_peer_info_t peer{};
  std::copy(mac.begin(), mac.end(), peer.peer_addr);
  peer.ifidx = WIFI_IF_STA;
  // Channel 0 follows the station or fallback AP. The application encrypts and authenticates every frame.
  return esp_now_add_peer(&peer) == ESP_OK;
}

void Link::setup() {
  if (esp_wifi_get_mac(WIFI_IF_STA, local_mac_.data()) != ESP_OK ||
      (role_ == Role::BEDROOM && local_mac_ != bedroom_)) {
    ESP_LOGE(TAG, "Wrong station MAC for this bridge configuration");
    mark_failed();
    return;
  }
  mbedtls_ccm_init(&crypto_);
  if (mbedtls_ccm_setkey(&crypto_, MBEDTLS_CIPHER_ID_AES, key_.data(), key_.size() * 8) != 0) {
    ESP_LOGE(TAG, "Could not initialize bridge encryption");
    mark_failed();
    return;
  }
  if (role_ == Role::MONITOR)
    return;
  if (esp_now_init() != ESP_OK) {
    ESP_LOGE(TAG, "Could not initialize ESP-NOW");
    mark_failed();
    return;
  }

  bool peers_ok = true;
  if (role_ == Role::RELAY) {
    peers_ok = add_peer(bedroom_);
  } else {
    for (const auto &relay : relays_)
      peers_ok = add_peer(relay.mac) && peers_ok;
  }
  if (!peers_ok) {
    ESP_LOGE(TAG, "Could not register the configured ESP-NOW peers");
    esp_now_deinit();
    mark_failed();
    return;
  }

  queue_ = xQueueCreateStatic(QUEUE_SIZE, sizeof(Frame), queue_storage_.data(), &queue_state_);
  receiver = this;
  if (esp_now_register_recv_cb(receive) != ESP_OK) {
    receiver = nullptr;
    esp_now_deinit();
    mark_failed();
  }
}

void Link::receive(const esp_now_recv_info_t *info, const uint8_t *bytes, int size) {
  if (receiver == nullptr || size < int(MAX_PACKET - SAMPLE_BYTES) || size > int(MAX_PACKET) ||
      std::memcmp(info->des_addr, receiver->local_mac_.data(), receiver->local_mac_.size()) != 0)
    return;
  Frame frame{};
  std::copy_n(info->src_addr, frame.from.size(), frame.from.begin());
  if (receiver->role_ == Role::RELAY ? frame.from != receiver->bedroom_ : !receiver->allowed(frame.from))
    return;
  frame.size = size;
  std::memcpy(frame.bytes.data(), bytes, size);
  if (xQueueSend(receiver->queue_, &frame, 0) == pdTRUE)
    App.wake_loop_threadsafe();
}

bool Link::send(const Mac &to, Kind kind, const Token &challenge, const uint8_t *payload, size_t size,
                const sockaddr_in *address) {
  const size_t body_size = 1 + challenge.size() + size;
  std::array<uint8_t, MAX_BODY> body{};
  body[0] = static_cast<uint8_t>(kind);
  std::copy(challenge.begin(), challenge.end(), body.begin() + 1);
  if (size != 0)
    std::memcpy(body.data() + 1 + challenge.size(), payload, size);

  const auto aad = associated_data(local_mac_, to);
  const Token nonce = new_token();
  std::array<uint8_t, MAX_PACKET> bytes;
  std::copy(nonce.begin(), nonce.end(), bytes.begin());
  uint8_t *encrypted = bytes.data() + nonce.size();
  if (mbedtls_ccm_encrypt_and_tag(&crypto_, body_size, nonce.data(), nonce.size(), aad.data(), aad.size(),
                                  body.data(), encrypted, encrypted + body_size, AUTH_TAG_BYTES) != 0)
    return false;
  const size_t packet_size = nonce.size() + body_size + AUTH_TAG_BYTES;
  if (kind == Kind::PANEL_POLL || kind == Kind::PANEL_SAMPLE || kind == Kind::PANEL_HEALTH)
    return send_lan(to, bytes.data(), packet_size, address);
  return esp_now_send(to.data(), bytes.data(), packet_size) == ESP_OK;
}

void Link::open_lan() {
  const int fd = lwip_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (fd < 0)
    return;
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(role_ == Role::RELAY ? RELAY_LAN_PORT : 0);
  address.sin_addr.s_addr = htonl(INADDR_ANY);
  const int enable_broadcast = 1;
  if (lwip_fcntl(fd, F_SETFL, O_NONBLOCK) < 0 ||
      (role_ == Role::MONITOR &&
       lwip_setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &enable_broadcast, sizeof(enable_broadcast)) < 0) ||
      lwip_bind(fd, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) < 0) {
    lwip_close(fd);
    return;
  }
  lan_socket_ = fd;
}

bool Link::send_lan(const Mac &to, const uint8_t *bytes, size_t size, const sockaddr_in *address) {
  if (lan_socket_ < 0)
    return false;
  sockaddr_in broadcast{};
  broadcast.sin_family = AF_INET;
  broadcast.sin_port = htons(RELAY_LAN_PORT);
  broadcast.sin_addr.s_addr = htonl(INADDR_BROADCAST);
  const auto &target = address == nullptr ? broadcast : *address;

  std::array<uint8_t, 2 * ESP_NOW_ETH_ALEN + MAX_PACKET> datagram;
  std::copy(local_mac_.begin(), local_mac_.end(), datagram.begin());
  std::copy(to.begin(), to.end(), datagram.begin() + local_mac_.size());
  const size_t header_size = local_mac_.size() + to.size();
  std::memcpy(datagram.data() + header_size, bytes, size);
  return lwip_sendto(lan_socket_, datagram.data(), header_size + size, 0,
                     reinterpret_cast<const sockaddr *>(&target), sizeof(target)) == int(header_size + size);
}

void Link::receive_lan(uint32_t now) {
  constexpr size_t header_size = 2 * ESP_NOW_ETH_ALEN;
  std::array<uint8_t, header_size + MAX_PACKET + 1> datagram;
  for (size_t count = 0; count < QUEUE_SIZE; ++count) {
    sockaddr_in address{};
    socklen_t address_size = sizeof(address);
    const int size = lwip_recvfrom(lan_socket_, datagram.data(), datagram.size(), 0,
                                   reinterpret_cast<sockaddr *>(&address), &address_size);
    if (size < 0)
      break;
    if (size < int(header_size + MAX_PACKET - SAMPLE_BYTES) || size > int(header_size + MAX_PACKET) ||
        std::memcmp(datagram.data() + local_mac_.size(), local_mac_.data(), local_mac_.size()) != 0)
      continue;
    Frame frame{};
    std::copy_n(datagram.data(), frame.from.size(), frame.from.begin());
    if (role_ == Role::RELAY ? frame.from != monitor_ : !allowed(frame.from))
      continue;
    frame.size = size - header_size;
    std::memcpy(frame.bytes.data(), datagram.data() + header_size, frame.size);
    handle(frame, now, &address);
  }
}

void Link::handle(const Frame &frame, uint32_t now, const sockaddr_in *address) {
  Token token;
  size_t body_size = frame.size - token.size() - AUTH_TAG_BYTES;
  const size_t envelope = 1 + token.size();
  if (body_size != envelope && body_size != envelope + token.size() &&
      body_size != envelope + HEALTH_BYTES && body_size != MAX_BODY)
    return;
  const auto aad = associated_data(frame.from, local_mac_);
  const uint8_t *encrypted = frame.bytes.data() + token.size();
  std::array<uint8_t, MAX_BODY> body;
  if (mbedtls_ccm_auth_decrypt(&crypto_, body_size, frame.bytes.data(), token.size(), aad.data(), aad.size(),
                                encrypted, body.data(), encrypted + body_size, AUTH_TAG_BYTES) != 0)
    return;
  std::copy_n(body.data() + 1, token.size(), token.begin());
  const auto kind = static_cast<Kind>(body[0]);
  const uint8_t *payload = body.data() + 1 + token.size();
  const size_t payload_size = body_size - 1 - token.size();

  if (role_ == Role::BEDROOM && !wifi_connected()) {
    const auto peer = std::find_if(relays_.begin(), relays_.end(),
                                   [&](const Peer &relay) { return relay.mac == frame.from; });
    if (kind == Kind::OFFER && phase_ == Phase::PROBING && token == challenge_ &&
        payload_size == token.size() && now - round_at_ <= DISCOVERY_MS && !peer->offered) {
      std::copy_n(payload, token.size(), peer->offer.begin());
      peer->offered = true;
    } else if (kind == Kind::ACK && phase_ == Phase::AWAITING_ACK && payload_size == 0 &&
               peer == relays_.begin() + candidate_ && token == peer->offer) {
      phase_ = Phase::IDLE;
      if (source_info_.build_time != 0) {
        std::array<uint8_t, 12> info;
        write_u32(info.data(), source_info_.radar_age_ms);
        write_u32(info.data() + 4, source_info_.build_hash);
        write_u32(info.data() + 8, source_info_.build_time);
        send(peer->mac, Kind::SOURCE_INFO, token, info.data(), info.size());
      }
    }
    return;
  }

  if (!wifi_connected())
    return;
  if (role_ == Role::RELAY) {
    if (frame.from == bedroom_ && kind == Kind::PROBE && payload_size == 0) {
      incoming_offer_ = new_token();
      offer_at_ = now;
      offer_pending_ = send(frame.from, Kind::OFFER, token, incoming_offer_.data(), incoming_offer_.size());
    } else if (frame.from == bedroom_ && kind == Kind::SAMPLE && payload_size == SAMPLE_BYTES &&
               offer_pending_ && now - offer_at_ < OFFER_TTL_MS && token == incoming_offer_) {
      Sample sample;
      if (!decode_sample(payload, sample) || sample.age_ms != 0)
        return;
      offer_pending_ = false;
      forwarded_ = sample;
      forwarded_at_ = now;
      have_forwarded_ = true;
      source_info_received_ = false;
      source_info_ = {};
      send(frame.from, Kind::ACK, token);
    } else if (frame.from == bedroom_ && kind == Kind::SOURCE_INFO && payload_size == 12 &&
               !offer_pending_ && have_forwarded_ && !source_info_received_ &&
               token == incoming_offer_ && now - forwarded_at_ < OFFER_TTL_MS) {
      source_info_ = {read_u32(payload), read_u32(payload + 4), read_u32(payload + 8)};
      source_info_received_ = true;
    } else if (address != nullptr && kind == Kind::PANEL_POLL && payload_size == 0) {
      if (have_forwarded_ && now - forwarded_at_ < SAMPLE_TTL_MS) {
        Sample sample = forwarded_;
        sample.age_ms = now - forwarded_at_;
        std::array<uint8_t, SAMPLE_BYTES> data;
        encode_sample(sample, data.data());
        send(frame.from, Kind::PANEL_SAMPLE, token, data.data(), data.size(), address);
      }
      send_health(frame.from, token, now, address);
    }
    return;
  }

  if (role_ != Role::MONITOR || address == nullptr || !round_started_ ||
      token != challenge_ || now - round_at_ >= PANEL_RESPONSE_MS)
    return;
  const auto peer = std::find_if(relays_.begin(), relays_.end(),
                                 [&](const Peer &relay) { return relay.mac == frame.from; });
  const uint32_t elapsed = now - round_at_;
  if (kind == Kind::PANEL_HEALTH && payload_size == HEALTH_BYTES && !peer->health_this_round) {
    peer->health_this_round = true;
    peer->has_reply = true;
    peer->last_reply = now;
    peer->health = {0, elapsed_age(read_u32(payload), elapsed),
                    {elapsed_age(read_u32(payload + 4), elapsed), read_u32(payload + 8), read_u32(payload + 12)},
                    int32_t(read_u32(payload + 16))};
    return;
  }
  if (kind != Kind::PANEL_SAMPLE || payload_size != SAMPLE_BYTES)
    return;
  Sample sample;
  if (!decode_sample(payload, sample))
    return;
  sample.age_ms += elapsed;
  if (!peer->health_this_round) {
    peer->has_reply = true;
    peer->last_reply = now;
    peer->health = {0, sample.age_ms};
  }
  if (sample.age_ms < SAMPLE_TTL_MS && (!best_panel_age_ || sample.age_ms < *best_panel_age_)) {
    best_panel_age_ = sample.age_ms;
    sample.relay_index = peer - relays_.begin();
    sample.relay_ip = address->sin_addr.s_addr;
    callbacks_.call(sample);
  }
}

void Link::send_health(const Mac &to, const Token &token, uint32_t now, const sockaddr_in *address) {
  const uint32_t age = have_forwarded_ ? now - forwarded_at_ : UNKNOWN_AGE;
  wifi_ap_record_t ap{};
  const int rssi = esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.rssi : 0;
  std::array<uint8_t, HEALTH_BYTES> data;
  write_u32(data.data(), age);
  write_u32(data.data() + 4, elapsed_age(source_info_.radar_age_ms, age));
  write_u32(data.data() + 8, age < SAMPLE_TTL_MS ? source_info_.build_hash : 0);
  write_u32(data.data() + 12, age < SAMPLE_TTL_MS ? source_info_.build_time : 0);
  write_u32(data.data() + 16, uint32_t(rssi));
  send(to, Kind::PANEL_HEALTH, token, data.data(), data.size(), address);
}

RelayHealth Link::relay_health(size_t index) const {
  const auto &peer = relays_.at(index);
  if (!peer.has_reply)
    return {};
  RelayHealth health = peer.health;
  health.heartbeat_age_ms = millis() - peer.last_reply;
  health.sample_age_ms = elapsed_age(health.sample_age_ms, health.heartbeat_age_ms);
  health.source.radar_age_ms = elapsed_age(health.source.radar_age_ms, health.heartbeat_age_ms);
  return health;
}

void Link::try_relay(uint32_t now) {
  while (candidate_ < relays_.size()) {
    const auto &peer = relays_[candidate_];
    if (peer.offered) {
      std::array<uint8_t, SAMPLE_BYTES> data;
      encode_sample(local_, data.data());
      if (send(peer.mac, Kind::SAMPLE, peer.offer, data.data(), data.size())) {
        phase_ = Phase::AWAITING_ACK;
        sent_at_ = now;
        return;
      }
    }
    ++candidate_;
  }
  phase_ = Phase::IDLE;
}

void Link::poll_relay(const Peer &peer) {
  sockaddr_in target{};
  target.sin_family = AF_INET;
  target.sin_port = htons(RELAY_LAN_PORT);
  target.sin_addr.s_addr = peer.ip;
  // Use broadcast discovery until the panel has reached this room directly.
  send(peer.mac, Kind::PANEL_POLL, challenge_, nullptr, 0, peer.ip ? &target : nullptr);
}

void Link::tick(uint32_t now) {
  if (role_ == Role::RELAY) {
    if (!wifi_connected()) {
      offer_pending_ = false;
      have_forwarded_ = false;
    } else if (have_forwarded_ && now - forwarded_at_ >= SAMPLE_TTL_MS) {
      have_forwarded_ = false;
    }
    return;
  }

  const bool active = role_ == Role::BEDROOM ? !wifi_connected() : wifi_connected();
  if (!active) {
    phase_ = Phase::IDLE;
    round_started_ = false;
    return;
  }

  if (!round_started_ || now - round_at_ >= PERIOD_MS) {
    round_started_ = true;
    round_at_ = now;
    challenge_ = new_token();
    probe_index_ = 0;
    phase_ = Phase::PROBING;
    best_panel_age_.reset();
    for (auto &peer : relays_) {
      peer.offered = false;
      peer.health_this_round = false;
    }
  }
  if (phase_ == Phase::PROBING) {
    if (probe_index_ < relays_.size() && now - round_at_ >= probe_index_ * PROBE_SPACING_MS) {
      const auto &peer = relays_[probe_index_++];
      if (role_ == Role::MONITOR)
        poll_relay(peer);
      else
        send(peer.mac, Kind::PROBE, challenge_);
    }
    if (role_ == Role::BEDROOM && now - round_at_ >= DISCOVERY_MS) {
      candidate_ = 0;
      try_relay(now);
    }
  } else if (phase_ == Phase::AWAITING_ACK && now - sent_at_ >= ACK_MS) {
    ++candidate_;
    try_relay(now);
  }
}

void Link::loop() {
  const uint32_t now = millis();
  if (queue_ != nullptr) {
    Frame frame;
    for (size_t count = 0; count < QUEUE_SIZE && xQueueReceive(queue_, &frame, 0) == pdTRUE; ++count)
      handle(frame, now);
  }
  if (role_ != Role::BEDROOM && wifi_connected()) {
    if (lan_socket_ < 0 && (last_lan_attempt_ == 0 || now - last_lan_attempt_ >= PERIOD_MS)) {
      last_lan_attempt_ = now;
      open_lan();
    }
    if (lan_socket_ >= 0 && now - last_lan_receive_ >= 30) {
      last_lan_receive_ = now;
      receive_lan(now);
    }
  } else if (lan_socket_ >= 0) {
    lwip_close(lan_socket_);
    lan_socket_ = -1;
  }
  tick(now);
}

}  // namespace esphome::hearthbeat_link
