#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace esphome::hearthbeat_room_monitor {

struct RoomHistory {
  static constexpr size_t ROOMS = 4;
  static constexpr size_t BINS = 288;
  static constexpr uint32_t BIN_SECONDS = 300;
  static constexpr uint32_t VALID_CLOCK = 1704067200;
  static constexpr uint8_t KNOWN = 1;
  static constexpr uint8_t OCCUPIED = 2;
  static constexpr uint8_t OUTAGE = 4;

  struct Bin {
    std::array<uint8_t, ROOMS> state{};
    std::array<uint8_t, ROOMS> pulse{};
    std::array<uint8_t, ROOMS> breathing{};
  };

  struct Vitals {
    std::array<std::array<uint8_t, ROOMS>, BINS> pulse{};
    std::array<std::array<uint8_t, ROOMS>, BINS> breathing{};
  };

  uint32_t newest{0};
  std::array<uint16_t, BINS> data{};

  bool update(uint32_t epoch, const Bin &values, Vitals *vitals = nullptr) {
    if (epoch < VALID_CLOCK)
      return false;
    const uint32_t slot = epoch / BIN_SECONDS;
    if (slot < newest)
      return false;
    const auto clear = [&](size_t index) {
      data[index] = 0;
      if (vitals) {
        vitals->pulse[index].fill(0);
        vitals->breathing[index].fill(0);
      }
    };
    if (newest == 0 || slot - newest >= BINS)
      for (size_t index = 0; index < BINS; ++index)
        clear(index);
    else
      for (uint32_t next = newest + 1; next <= slot; ++next)
        clear(next % BINS);
    newest = slot;
    const size_t index = slot % BINS;
    for (size_t room = 0; room < ROOMS; ++room) {
      data[index] |= uint16_t(values.state[room] & 7) << (room * 3);
      if (vitals && values.pulse[room])
        vitals->pulse[index][room] = values.pulse[room];
      if (vitals && values.breathing[room])
        vitals->breathing[index][room] = values.breathing[room];
    }
    return true;
  }

  Bin bin(uint32_t slot, const Vitals *vitals = nullptr) const {
    Bin values;
    if (slot > newest || newest - slot >= BINS)
      return values;
    const size_t index = slot % BINS;
    for (size_t room = 0; room < ROOMS; ++room)
      values.state[room] = (data[index] >> (room * 3)) & 7;
    if (vitals) {
      values.pulse = vitals->pulse[index];
      values.breathing = vitals->breathing[index];
    }
    return values;
  }
};

struct OutageAlert {
  static constexpr uint64_t DELAY_MS = 120000;
  enum class Event : uint8_t { NONE, OFFLINE, RECOVERED };

  Event evaluate(uint64_t now, bool known, bool offline) {
    if (!known)
      return Event::NONE;
    if (!offline) {
      since = 0;
      return reported ? Event::RECOVERED : Event::NONE;
    }
    if (since == 0)
      since = now;
    return !reported && now - since >= DELAY_MS ? Event::OFFLINE : Event::NONE;
  }

  void delivered(Event event) { reported = event == Event::OFFLINE; }

 private:
  uint64_t since{0};
  bool reported{false};
};

}  // namespace esphome::hearthbeat_room_monitor
