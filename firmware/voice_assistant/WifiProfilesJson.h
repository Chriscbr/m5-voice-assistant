#pragma once
#include <ArduinoJson.h>
#include "WifiProfiles.h"

namespace wifi_profiles {
inline bool jsonText(JsonVariantConst value, size_t max) {
  if (!value.is<const char*>()) return false;
  const auto text = value.as<JsonString>();
  return text.size() <= max && text.size() == strlen(text.c_str());
}
inline void encode(JsonDocument& doc, const List& profiles, bool secrets) {
  doc.clear(); doc["version"] = 1;
  auto items = doc["networks"].to<JsonArray>();
  for (size_t i = 0; i < profiles.count; ++i) {
    auto item = items.add<JsonObject>();
    item["ssid"] = profiles.entries[i].ssid;
    if (secrets) item["password"] = profiles.entries[i].password;
    else { item["secured"] = profiles.entries[i].password[0] != 0; item["preferred"] = i == 0; }
  }
}
inline bool decode(JsonVariantConst doc, List& profiles) {
  if (!doc["version"].is<int>() || doc["version"].as<int>() != 1 ||
      !doc["networks"].is<JsonArrayConst>() || doc["networks"].size() > Capacity) return false;
  List parsed;
  for (const auto item : doc["networks"].as<JsonArrayConst>()) {
    if (!jsonText(item["ssid"], 32) || !jsonText(item["password"], 64) ||
        parsed.put("", item["ssid"], item["password"]) != Result::Ok) return false;
  }
  profiles = parsed; return true;
}
inline Result mutate(List& profiles, const char* action, JsonVariantConst body) {
  if (!jsonText(body["ssid"], 32)) return Result::InvalidName;
  const char* ssid = body["ssid"];
  if (!strcmp(action, "forget")) return profiles.forget(ssid);
  if (!strcmp(action, "prefer")) return profiles.prefer(ssid);
  if (strcmp(action, "save")) return Result::InvalidData;
  if (!body["original_ssid"].isNull() && !jsonText(body["original_ssid"], 32)) return Result::InvalidName;
  if (!body["open"].isNull() && !body["open"].is<bool>()) return Result::InvalidData;
  if (!body["password"].isNull() && !jsonText(body["password"], 64)) return Result::InvalidPassword;
  const char* original = body["original_ssid"] | "";
  const char* password = body["password"] | "";
  const bool open = body["open"] | false;
  if (!open && !*original && !*password) return Result::InvalidPassword;
  if (!open && *original && !*password) {
    const int index = profiles.find(original);
    if (index < 0) return Result::NotFound;
    if (!profiles.entries[index].password[0]) return Result::InvalidPassword;
  }
  return profiles.put(original, ssid, open ? "" : password, !open && *original && !*password);
}
} // namespace wifi_profiles
