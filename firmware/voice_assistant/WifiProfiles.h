#pragma once
#include <array>
#include <cstddef>
#include <cstring>

namespace wifi_profiles {
constexpr size_t Capacity = 8;
struct Profile { char ssid[33] = {}, password[65] = {}; };
enum class Result { Ok, InvalidName, InvalidPassword, Duplicate, NotFound, Full, StorageError, InvalidData };
inline bool validName(const char* value) {
  if (!value || !*value || strlen(value) > 32) return false;
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(value); *p; ++p)
    if (*p < 32 || *p == 127) return false;
  return true;
}
inline bool validPassword(const char* value) {
  if (!value) return false;
  const auto size = strlen(value);
  if (!size) return true;
  if (size < 8 || size > 64) return false;
  for (size_t i = 0; i < size; ++i) {
    const unsigned char c = value[i];
    if (c < 32 || c == 127) return false;
    if (size == 64 && !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
  }
  return true;
}
struct List {
  std::array<Profile, Capacity> entries{};
  size_t count = 0;
  int find(const char* ssid) const {
    if (!ssid) return -1;
    for (size_t i = 0; i < count; ++i) if (!strcmp(entries[i].ssid, ssid)) return int(i);
    return -1;
  }
  Result put(const char* original, const char* ssid, const char* password, bool keepPassword = false) {
    if (!validName(ssid)) return Result::InvalidName;
    const bool editing = original && *original;
    const int index = editing ? find(original) : -1, duplicate = find(ssid);
    if (editing && index < 0) return Result::NotFound;
    if (duplicate >= 0 && duplicate != index) return Result::Duplicate;
    if (!editing && count == Capacity) return Result::Full;
    if (keepPassword && !editing) return Result::InvalidPassword;
    const char* secret = keepPassword ? entries[index].password : password;
    if (!validPassword(secret)) return Result::InvalidPassword;
    Profile profile;
    strcpy(profile.ssid, ssid); strcpy(profile.password, secret);
    entries[editing ? size_t(index) : count++] = profile;
    return Result::Ok;
  }
  Result forget(const char* ssid) {
    const int index = find(ssid);
    if (index < 0) return Result::NotFound;
    for (size_t i = size_t(index) + 1; i < count; ++i) entries[i - 1] = entries[i];
    entries[--count] = {};
    return Result::Ok;
  }
  Result prefer(const char* ssid) {
    const int index = find(ssid);
    if (index < 0) return Result::NotFound;
    const auto profile = entries[index];
    for (int i = index; i > 0; --i) entries[i] = entries[i - 1];
    entries[0] = profile; return Result::Ok;
  }
};
inline const char* message(Result result) {
  switch (result) {
    case Result::Ok: return "Saved on your Captain.";
    case Result::InvalidName: return "Use a Wi-Fi name of 1 to 32 bytes, without control characters.";
    case Result::InvalidPassword: return "Use 8 to 63 password bytes, a 64-digit hex key, or select a network with no password.";
    case Result::Duplicate: return "That network is already saved. Choose Edit to change it.";
    case Result::NotFound: return "That network was removed. Refresh the list and try again.";
    case Result::Full: return "Eight networks are saved. Forget one before adding another.";
    case Result::StorageError: return "Couldn't save to the device. Please try again.";
    default: return "Check the network details and try again.";
  }
}
} // namespace wifi_profiles
