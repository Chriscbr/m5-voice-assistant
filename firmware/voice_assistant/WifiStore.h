#pragma once
#include "WifiProfilesJson.h"

namespace wifi_store {
bool load(wifi_profiles::List& profiles);
// Each successful mutation commits the complete list as one NVS value.
wifi_profiles::Result mutate(const char* action, JsonVariantConst body, wifi_profiles::List& result);
bool provision(const char* ssid, const char* password);
bool setupPassword(char (&password)[11]);
}
