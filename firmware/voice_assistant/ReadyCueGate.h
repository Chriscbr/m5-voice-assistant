#pragma once
#include <cstdint>

// Announce each usable session once. A muted or already busy device consumes
// the event too, so the cue never appears late over a conversation.
class ReadyCueGate {
 public:
  bool pending(uint32_t session, bool ready) const {
    return ready && session != 0 && session != last_;
  }
  // Consume only after successfully scheduling sound, or explicitly skipping
  // a muted/busy session. Hardware initialization failure must remain pending.
  void consume(uint32_t session) { last_ = session; }
 private:
  uint32_t last_ = 0;
};
