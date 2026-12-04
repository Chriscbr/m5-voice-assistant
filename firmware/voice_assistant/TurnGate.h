#pragma once
#include <cstdint>
#include <string>

// Response metadata binds every response to the PTT turn which requested it.
// Late audio / response.done from an interrupted turn cannot affect a new turn.
class TurnGate {
 public:
  uint32_t epoch = 0;
  std::string response;
  bool active = false;
  void reset(uint32_t value) { epoch = value; response.clear(); active = false; }
  bool created(uint32_t value, const std::string& id, uint32_t current) {
    if (value != current || value != epoch) return false;
    response = id; active = true; return true;
  }
  bool accepts(const std::string& id, uint32_t current) const {
    return epoch == current && !response.empty() && response == id;
  }
  bool done(const std::string& id, uint32_t current) {
    if (!accepts(id, current)) return false;
    active = false; return true;
  }
};
