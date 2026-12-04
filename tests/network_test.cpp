#include "ButtonChord.h"
#include "WifiProfilesJson.h"
#include "WifiQr.h"
#include <cassert>
#include <cstdio>
#include <string>

int main() {
  ButtonChord chord;
  assert(!chord.update(0,true,false).left);
  assert(chord.update(50,false,false).left);
  assert(!chord.update(60,false,true).right);
  assert(chord.update(90,false,false).right);
  chord.update(100,true,false);
  assert(!chord.update(200,true,true).setup);
  assert(!chord.update(1200,true,true).setup); // Strictly longer than a second.
  const auto held = chord.update(1201,true,true);
  assert(held.setup && !held.left && !held.right);
  assert(!chord.update(9000,true,true).setup);
  assert(!chord.update(9100,false,true).left);
  const auto released = chord.update(9200,false,false);
  assert(!released.left && !released.right && !released.setup);
  chord.update(9300,true,true);
  assert(!chord.update(9350,false,true).left); // A short chord suppresses both singles too.
  assert(!chord.update(9400,false,false).right);
  chord.update(0xfffffff0,true,true);
  assert(chord.update(1000,true,true).setup); // Millisecond counter wrap.

  using namespace wifi_profiles;
  assert(validName("Office Wi-Fi")); assert(!validName("")); assert(!validName("bad\nname"));
  assert(validName("界界界界界界界界界界ab"));
  assert(!validName("界界界界界界界界界界界"));
  assert(validPassword("")); assert(validPassword("password8")); assert(!validPassword("short"));
  assert(validPassword(std::string(64,'a').c_str())); assert(!validPassword(std::string(64,'g').c_str()));
  List profiles;
  assert(profiles.put("","Home","home-password") == Result::Ok);
  assert(profiles.put("","Office","office-password") == Result::Ok);
  assert(profiles.put("","Home","different-password") == Result::Duplicate);
  assert(profiles.put("Office","Work",nullptr,true) == Result::Ok);
  assert(!strcmp(profiles.entries[1].password,"office-password"));
  assert(profiles.put("Work","Home","change-password") == Result::Duplicate);
  assert(profiles.count==2 && profiles.find("Work")==1);
  assert(profiles.prefer("Work")==Result::Ok && profiles.find("Work")==0);

  JsonDocument doc; encode(doc,profiles,true);
  std::string flash; serializeJson(doc,flash);
  List rebooted; JsonDocument read;
  assert(!deserializeJson(read,flash)); assert(decode(read.as<JsonVariantConst>(),rebooted));
  assert(rebooted.count==2 && !strcmp(rebooted.entries[0].password,"office-password"));
  encode(doc,rebooted,false); std::string publicJson; serializeJson(doc,publicJson);
  assert(publicJson.find("office-password")==std::string::npos && publicJson.find("home-password")==std::string::npos);
  assert(publicJson.find("\"password\"")==std::string::npos && doc["networks"][0]["preferred"]==true);

  JsonDocument mutation;
  assert(!deserializeJson(mutation,R"({"ssid":"Work","original_ssid":"Work","password":"","open":false})"));
  assert(mutate(rebooted,"save",mutation.as<JsonVariantConst>())==Result::Ok);
  assert(!strcmp(rebooted.entries[0].password,"office-password"));
  mutation["open"]=true;
  assert(mutate(rebooted,"save",mutation.as<JsonVariantConst>())==Result::Ok);
  assert(!rebooted.entries[0].password[0]);
  mutation["open"]=false;
  assert(mutate(rebooted,"save",mutation.as<JsonVariantConst>())==Result::InvalidPassword);
  assert(!deserializeJson(mutation,R"({"ssid":"Null\u0000name","password":"password8"})"));
  assert(mutate(rebooted,"save",mutation.as<JsonVariantConst>())==Result::InvalidName);

  const auto unchanged = rebooted;
  assert(!deserializeJson(read,R"({"version":1,"networks":[{"ssid":"A","password":"password8"},{"ssid":"A","password":"password8"}]})"));
  assert(!decode(read.as<JsonVariantConst>(),rebooted));
  assert(rebooted.count==unchanged.count && rebooted.find("Home")>=0);
  assert(!deserializeJson(read,R"({"version":"1","networks":[]})"));
  assert(!decode(read.as<JsonVariantConst>(),rebooted));
  assert(!deserializeJson(read,R"({"version":1,"networks":[]})"));
  assert(decode(read.as<JsonVariantConst>(),rebooted) && rebooted.count==0); // Forgotten entries stay forgotten.

  for(size_t i=0;i<Capacity;++i) {
    const std::string name="Network "+std::to_string(i);
    assert(rebooted.put("",name.c_str(),"password8")==Result::Ok);
  }
  assert(rebooted.put("","Ninth","password8")==Result::Full && rebooted.count==Capacity);
  assert(rebooted.forget("Network 0")==Result::Ok && rebooted.count==Capacity-1);
  assert(rebooted.find("Network 0")==-1 && rebooted.find("Network 1")==0);
  assert(rebooted.forget("Missing")==Result::NotFound);
  char qr[256];
  assert(wifi_qr::make(qr,sizeof(qr),"Captain Setup-ABCD","abcdefghjk"));
  assert(!strcmp(qr,"WIFI:T:WPA;S:Captain Setup-ABCD;P:abcdefghjk;;"));
  assert(strlen(qr)<=53); // Fits a version-3 byte QR at five pixels/module.
  assert(wifi_qr::make(qr,sizeof(qr),"Lab;room","pass:word"));
  assert(!strcmp(qr,"WIFI:T:WPA;S:Lab\\;room;P:pass\\:word;;"));
  assert(!wifi_qr::make(qr,4,"SSID","password8") && !qr[0]);
  assert(!wifi_qr::make(nullptr,0,"SSID","password8"));
  puts("PASS: hidden button chord, Wi-Fi profile edits, priority, limits, flash JSON round-trip and secret-free responses");
}
