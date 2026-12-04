#pragma once
#include <cstddef>
#include <cstring>

namespace wifi_qr {
// Standard Wi-Fi QR payload, understood by iPhone/Android camera scanners.
inline bool make(char* output, size_t capacity, const char* ssid, const char* password) {
  if (!output || !capacity || !ssid || !password) return false;
  size_t at = 0; output[0] = 0;
  auto character = [&](char c) {
    if (at + 1 >= capacity) return false;
    output[at++] = c; output[at] = 0; return true;
  };
  auto text = [&](const char* value, bool escape) {
    for (; *value; ++value) {
      if (escape && strchr("\\;,:\"", *value) && !character('\\')) return false;
      if (!character(*value)) return false;
    }
    return true;
  };
  const bool ok = text("WIFI:T:WPA;S:",false) && text(ssid,true) && text(";P:",false) &&
      text(password,true) && text(";;",false);
  if (!ok) output[0] = 0;
  return ok;
}
}
