#include "WifiSetup.h"
#include "WifiStore.h"
#include "PortalPage.h"
#include "PortalAddress.h"
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <esp_wifi.h>
#include <esp_system.h>
#include <algorithm>

namespace captain_wifi {
namespace {
WebServer server(IPAddress(192,168,4,1), 80);
DNSServer dns;
bool active = false, routesReady = false, scanning = false, scanError = false;
uint32_t touchedAt = 0, exitAt = 0;
String token;
JsonDocument scanResults;
wifi_profiles::List candidates;
size_t order[wifi_profiles::Capacity] = {}, nextCandidate = 0;
enum class JoinPhase { Idle, Scan, Join, Pause, Backoff };
JoinPhase phase = JoinPhase::Idle;
uint32_t phaseAt = 0;
bool wasConnected = false;

void stopScan() {
  esp_wifi_scan_stop(); WiFi.scanDelete(); scanning = false;
}
void headers() {
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("X-Content-Type-Options", "nosniff");
  server.sendHeader("Referrer-Policy", "no-referrer");
}
void sendJson(int status, JsonDocument& doc) {
  headers(); String wire; serializeJson(doc, wire); server.send(status,"application/json",wire); touchedAt = millis();
}
void error(int status, const char* message) {
  JsonDocument doc; doc["ok"] = false; doc["message"] = message; sendJson(status,doc);
}
bool authorized() {
  if (server.header("X-Captain-Token") != token) { error(403,"Reopen the setup page and try again."); return false; }
  return true;
}
bool body(JsonDocument& doc) {
  if (!authorized()) return false;
  const String wire = server.arg("plain");
  if (server.header("Content-Type").indexOf("application/json") != 0 || wire.length() > 1024 ||
      deserializeJson(doc,wire) || !doc.is<JsonObject>()) {
    error(400,"Check the network details and try again."); return false;
  }
  return true;
}
void list() {
  wifi_profiles::List profiles;
  if (!wifi_store::load(profiles)) { error(500,"Couldn't read saved networks."); return; }
  JsonDocument doc; wifi_profiles::encode(doc,profiles,false); doc["ok"] = true; sendJson(200,doc);
}
void mutation(const char* action) {
  JsonDocument request;
  if (!body(request)) return;
  wifi_profiles::List profiles;
  const auto outcome = wifi_store::mutate(action,request.as<JsonVariantConst>(),profiles);
  if (outcome != wifi_profiles::Result::Ok) {
    const int status = outcome == wifi_profiles::Result::StorageError ? 500 :
        outcome == wifi_profiles::Result::NotFound ? 404 :
        outcome == wifi_profiles::Result::Duplicate || outcome == wifi_profiles::Result::Full ? 409 : 400;
    error(status,wifi_profiles::message(outcome)); return;
  }
  JsonDocument doc; wifi_profiles::encode(doc,profiles,false); doc["ok"] = true;
  doc["message"] = wifi_profiles::message(outcome); sendJson(200,doc);
}
void scanStart() {
  if (!authorized()) return;
  if (!scanning) {
    WiFi.scanDelete(); scanResults.clear(); scanError = false;
    scanning = WiFi.scanNetworks(true,true,false,100) == WIFI_SCAN_RUNNING;
    if (!scanning) scanError = true;
  }
  JsonDocument doc; doc["ok"] = true; sendJson(200,doc);
}
void scanPoll() {
  if (scanning) {
    const int count = WiFi.scanComplete();
    if (count != WIFI_SCAN_RUNNING) {
      scanning = false; scanError = count < 0;
      auto items = scanResults["networks"].to<JsonArray>();
      int indices[32]; const int size = std::min(count,32);
      for (int i = 0; i < size; ++i) indices[i] = i;
      std::sort(indices,indices + std::max(0,size),[](int a,int b){return WiFi.RSSI(a)>WiFi.RSSI(b);});
      for (int at = 0; at < size; ++at) {
        const int i = indices[at]; const String ssid = WiFi.SSID(i);
        if (!ssid.length() || ssid == WiFi.softAPSSID()) continue;
        bool duplicate = false;
        for (auto item : items) if (ssid == item["ssid"].as<const char*>()) { duplicate = true; break; }
        if (duplicate) continue;
        auto item = items.add<JsonObject>(); item["ssid"] = ssid; item["rssi"] = WiFi.RSSI(i);
        item["secured"] = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
        item["enterprise"] = WiFi.encryptionType(i) == WIFI_AUTH_WPA2_ENTERPRISE;
        if (items.size() >= 16) break;
      }
      WiFi.scanDelete();
    }
  }
  JsonDocument doc;
  doc["ok"] = true; doc["scanning"] = scanning; doc["error"] = scanError;
  if (scanResults["networks"].is<JsonArray>()) doc["networks"] = scanResults["networks"];
  else doc["networks"].to<JsonArray>();
  sendJson(200,doc);
}
void setupRoutes() {
  if (routesReady) return;
  const char* headerNames[] = {"X-Captain-Token", "Content-Type"}; server.collectHeaders(headerNames,2);
  server.on("/",HTTP_GET,[]{
    headers(); server.sendHeader("Content-Security-Policy","default-src 'self'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; img-src 'self' data:; connect-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'self'");
    String page(PortalPage); page.replace("__CAPTAIN_TOKEN__",token); server.send(200,"text/html; charset=utf-8",page); touchedAt = millis();
  });
  server.on("/api/networks",HTTP_GET,[]{if(authorized())list();});
  server.on("/api/networks",HTTP_POST,[]{mutation("save");});
  server.on("/api/networks",HTTP_DELETE,[]{mutation("forget");});
  server.on("/api/prefer",HTTP_POST,[]{mutation("prefer");});
  server.on("/api/scan",HTTP_POST,scanStart); server.on("/api/scan",HTTP_GET,[]{if(authorized())scanPoll();});
  server.on("/api/done",HTTP_POST,[]{
    if (!authorized()) return;
    JsonDocument doc; doc["ok"] = true; sendJson(200,doc); exitAt = millis()+700;
  });
  server.onNotFound([]{
    if (server.uri().startsWith("/api/")) { error(404,"That action isn't available."); return; }
    headers(); server.sendHeader("Location",captain_portal::Url,true); server.send(302,"text/plain","");
  });
  routesReady = true;
}
void tryNext() {
  if (nextCandidate >= candidates.count) { phase = JoinPhase::Backoff; phaseAt = millis(); return; }
  const auto& profile = candidates.entries[order[nextCandidate++]];
  WiFi.begin(profile.ssid,profile.password);
  phase = JoinPhase::Join; phaseAt = millis();
}
}
void begin() {
  WiFi.persistent(false); WiFi.setAutoReconnect(false); WiFi.mode(WIFI_STA); WiFi.setSleep(false);
  resetJoin();
}
void resetJoin() {
  stopScan(); WiFi.disconnect(false,false); phase = JoinPhase::Idle; wasConnected = false;
}
bool join() {
  if (WiFi.status() == WL_CONNECTED) { wasConnected = true; return true; }
  if (wasConnected) { resetJoin(); }
  const auto now = millis();
  if (phase == JoinPhase::Idle) {
    candidates = {};
    wifi_store::load(candidates);
    if (!candidates.count) { phase = JoinPhase::Backoff; phaseAt = now; return false; }
    WiFi.scanDelete();
    if (WiFi.scanNetworks(true,true,false,100) == WIFI_SCAN_RUNNING) { phase = JoinPhase::Scan; phaseAt = now; }
    else { for(size_t i=0;i<candidates.count;++i)order[i]=i;nextCandidate=0;tryNext(); }
  } else if (phase == JoinPhase::Scan) {
    const int count = WiFi.scanComplete();
    if (count == WIFI_SCAN_RUNNING && now-phaseAt < 6000) return false;
    bool visible[wifi_profiles::Capacity] = {};
    for (size_t i = 0; i < candidates.count; ++i)
      for (int j = 0; j < count; ++j) if (WiFi.SSID(j) == candidates.entries[i].ssid) visible[i] = true;
    size_t at = 0;
    for (bool available : {true,false})
      for (size_t i = 0; i < candidates.count; ++i) if (visible[i] == available) order[at++] = i;
    stopScan(); nextCandidate = 0; tryNext();
  } else if (phase == JoinPhase::Join) {
    const auto state = WiFi.status();
    if (now-phaseAt > 8000 || (now-phaseAt > 1500 && (state == WL_CONNECT_FAILED || state == WL_NO_SSID_AVAIL))) {
      WiFi.disconnect(false,false); phase = JoinPhase::Pause; phaseAt = now;
    }
  } else if (phase == JoinPhase::Pause && now-phaseAt > 200) tryNext();
  else if (phase == JoinPhase::Backoff && now-phaseAt > 5000) phase = JoinPhase::Idle;
  return false;
}
bool portalActive() { return active; }
bool startPortal() {
  resetJoin();
  WiFi.mode(WIFI_AP_STA); WiFi.setSleep(false);
  char ssid[33], password[11] = {};
  snprintf(ssid,sizeof(ssid),"Captain Setup-%04X",unsigned(ESP.getEfuseMac() & 0xffff));
  if (!wifi_store::setupPassword(password)) { WiFi.mode(WIFI_STA); return false; }
  char session[33]; for(size_t i=0;i<4;++i)snprintf(session+i*8,9,"%08lx",(unsigned long)esp_random()); token=session;
  if (!WiFi.softAPConfig(IPAddress(192,168,4,1),IPAddress(192,168,4,1),IPAddress(255,255,255,0)) ||
      !WiFi.softAP(ssid,password,1,0,3)) { WiFi.mode(WIFI_STA); return false; }
  setupRoutes(); server.begin(); dns.start(53,"*",IPAddress(192,168,4,1));
  // .local uses multicast DNS on iPhone/macOS. Keep the captive DNS responder
  // as well for clients that use the access point's regular DNS server.
  shared.portalNameReady = MDNS.begin(captain_portal::Hostname);
  if (shared.portalNameReady) MDNS.addService("http","tcp",80);
  Serial.printf("VOICE_WIFI_NAME_READY %d\n", int(shared.portalNameReady.load()));
  scanResults.clear(); scanning = scanError = false; exitAt=0; touchedAt=millis(); active=true;
  xSemaphoreTake(shared.mutex,portMAX_DELAY);
  strlcpy(shared.portalSsid,ssid,sizeof(shared.portalSsid)); strlcpy(shared.portalPassword,password,sizeof(shared.portalPassword));
  xSemaphoreGive(shared.mutex);
  shared.portalActive=true; shared.connection=Connection::Portal; shared.message("Wi-Fi setup");
  Serial.println("VOICE_WIFI_SETUP_READY"); return true;
}
void pollPortal() {
  dns.processNextRequest(); server.handleClient(); shared.portalClients=WiFi.softAPgetStationNum();
  if ((exitAt && int32_t(millis()-exitAt)>=0) || millis()-touchedAt>600000) shared.portalRequested=false;
}
void stopPortal() {
  server.stop(); dns.stop(); MDNS.end(); shared.portalNameReady=false;
  stopScan(); WiFi.softAPdisconnect(false); WiFi.mode(WIFI_STA); token="";
  active=false; shared.portalActive=false; shared.portalClients=0;
  xSemaphoreTake(shared.mutex,portMAX_DELAY); shared.portalPassword[0]=0; shared.portalSsid[0]=0; xSemaphoreGive(shared.mutex);
  shared.networksChanged=false; resetJoin(); Serial.println("VOICE_WIFI_SETUP_CLOSED");
}
}
