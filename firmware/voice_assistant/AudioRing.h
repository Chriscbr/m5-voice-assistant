#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Caller provides storage and synchronization; no allocation in the audio path.
class AudioRing {
 public:
  void init(uint8_t* data, size_t capacity) { data_ = data; capacity_ = capacity; clear(); }
  void clear() { read_ = write_ = used_ = 0; }
  size_t size() const { return used_; }
  size_t free() const { return capacity_ - used_; }
  bool push(const uint8_t* source, size_t n) {
    if (n > free()) return false;  // Never silently overwrite unheard audio.
    const auto first = std::min(n, capacity_ - write_);
    std::memcpy(data_ + write_, source, first);
    std::memcpy(data_, source + first, n - first);
    write_ = (write_ + n) % capacity_; used_ += n;
    return true;
  }
  size_t pop(uint8_t* destination, size_t n) {
    n = std::min(n, used_);
    const auto first = std::min(n, capacity_ - read_);
    std::memcpy(destination, data_ + read_, first);
    std::memcpy(destination + first, data_, n - first);
    read_ = (read_ + n) % capacity_; used_ -= n;
    return n;
  }
 private:
  uint8_t* data_ = nullptr;
  size_t capacity_ = 0, read_ = 0, write_ = 0, used_ = 0;
};
