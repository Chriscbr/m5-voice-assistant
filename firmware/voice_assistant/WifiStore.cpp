#include <Preferences.h>
#include <esp_system.h>
#include "Shared.h"
#include "WifiStore.h"

namespace wifi_store {
namespace {
struct Lock {
  Lock() { xSemaphoreTake(shared.profileMutex, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(shared.profileMutex); }
};
bool save(Preferences& prefs, const wifi_profiles::List& profiles) {
  JsonDocument doc; wifi_profiles::encode(doc, profiles, true);
  String wire; serializeJson(doc, wire);
  return !doc.overflowed() && prefs.putString("networks", wire) == wire.length();
}
bool read(Preferences& prefs, wifi_profiles::List& profiles) {
  if (prefs.isKey("networks")) {
    JsonDocument doc;
    return !deserializeJson(doc, prefs.getString("networks")) && wifi_profiles::decode(doc.as<JsonVariantConst>(), profiles);
  }
  // Upgrade this app's original one-network settings, once. An explicitly
  // saved empty list is authoritative and never re-imports a forgotten entry.
  const String ssid = prefs.getString("ssid"), password = prefs.getString("password");
  wifi_profiles::List imported;
  if (ssid.length() && imported.put("", ssid.c_str(), password.c_str()) != wifi_profiles::Result::Ok) return false;
  if (!save(prefs, imported)) return false;
  profiles = imported; return true;
}
}
bool load(wifi_profiles::List& profiles) {
  Lock lock; Preferences prefs;
  if (!prefs.begin("captain-voice", false)) return false;
  const bool ok = read(prefs, profiles); prefs.end();
  shared.networkCount = ok ? profiles.count : 0;
  return ok;
}
wifi_profiles::Result mutate(const char* action, JsonVariantConst body, wifi_profiles::List& result) {
  Lock lock; Preferences prefs;
  if (!prefs.begin("captain-voice", false)) return wifi_profiles::Result::StorageError;
  wifi_profiles::List profiles;
  read(prefs, profiles); // A fresh save can repair an unreadable Wi-Fi list.
  auto outcome = wifi_profiles::mutate(profiles, action, body);
  if (outcome == wifi_profiles::Result::Ok && !save(prefs, profiles)) outcome = wifi_profiles::Result::StorageError;
  prefs.end();
  if (outcome == wifi_profiles::Result::Ok) {
    result = profiles; shared.networkCount = profiles.count; shared.networksChanged = true;
  }
  return outcome;
}
bool provision(const char* ssid, const char* password) {
  Lock lock; Preferences prefs;
  if (!prefs.begin("captain-voice", false)) return false;
  wifi_profiles::List profiles;
  read(prefs, profiles);
  const bool ok = profiles.put(profiles.find(ssid) >= 0 ? ssid : "", ssid, password) == wifi_profiles::Result::Ok &&
      profiles.prefer(ssid) == wifi_profiles::Result::Ok && save(prefs, profiles);
  prefs.end();
  if (ok) { shared.networkCount = profiles.count; shared.networksChanged = true; }
  return ok;
}
bool setupPassword(char (&password)[11]) {
  Lock lock; Preferences prefs;
  if (!prefs.begin("captain-voice", false)) return false;
  const String saved = prefs.getString("setup_pass");
  if (saved.length() == 10 && wifi_profiles::validPassword(saved.c_str())) {
    strlcpy(password, saved.c_str(), sizeof(password)); prefs.end(); return true;
  }
  // Keep the device's setup password stable so a phone can rejoin next time.
  static constexpr char alphabet[] = "abcdefghjkmnpqrstuvwxyz23456789";
  for (size_t i=0;i<10;++i) password[i]=alphabet[esp_random()%(sizeof(alphabet)-1)];
  password[10]=0;
  const bool ok = prefs.putString("setup_pass",password)==10;
  prefs.end(); return ok;
}
}
