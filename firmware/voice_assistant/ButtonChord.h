#pragma once
#include <cstdint>

class ButtonChord {
 public:
  struct Events { bool left = false, right = false, setup = false; };
  Events update(uint32_t now, bool left, bool right) {
    Events events;
    if (left && right) {
      if (!(left_ && right_)) bothAt_ = now;
      suppressed_ = true;
      if (!fired_ && uint32_t(now - bothAt_) > 1000) { events.setup = true; fired_ = true; }
    }
    if (!suppressed_) {
      events.left = left_ && !left;
      events.right = right_ && !right;
    }
    if (!left && !right) suppressed_ = fired_ = false;
    left_ = left; right_ = right;
    return events;
  }
 private:
  bool left_ = false, right_ = false, suppressed_ = false, fired_ = false;
  uint32_t bothAt_ = 0;
};
