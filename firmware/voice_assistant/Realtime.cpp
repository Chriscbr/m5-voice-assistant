#include "Shared.h"
#include "TurnGate.h"
#include "TrustBundle.h"
#include "WifiSetup.h"
#include <ArduinoJson.h>
#include <WebSocketsClient.h>
#include <WiFi.h>
#include <mbedtls/base64.h>
#include <time.h>

namespace {
class VoiceSocket : public WebSocketsClient {
 public:
  void loop() {
    WebSocketsClient::loop();
    // Inspect an unsuccessful TLS attempt before the library frees its client.
    if (_client.ssl && _client.status == WSC_NOT_CONNECTED) {
      char error[96]; const int code = _client.ssl->lastError(error, sizeof(error));
      if (code) Serial.printf("VOICE_TLS_ERROR %d %s\n", code, error);
    }
  }
};
VoiceSocket socket;
Settings* config;
TurnGate gate;
String itemId, interruptedItem, fragments;
uint32_t outputSamples = 0, connectionAt = 0, sessionAt = 0;
bool connected = false, capturing = false, socketStarted = false;

void fail(const char* reason) {
  shared.message(reason); shared.failed = true;
}
bool send(JsonDocument& document) {
  String wire; serializeJson(document, wire);
  if (!socket.sendTXT(wire)) { fail("Connection lost. Press New chat."); return false; }
  return true;
}
void event(const char* type) {
  JsonDocument document; document["type"] = type; send(document);
}
void cancel(const String& id) {
  JsonDocument d; d["type"] = "response.cancel";
  if (id.length()) d["response_id"] = id;
  send(d);
}
void removeItem(const String& id) {
  if (!id.length()) return;
  JsonDocument d; d["type"] = "conversation.item.delete"; d["item_id"] = id; send(d);
}
void configureSession() {
  JsonDocument d;
  d["type"] = "session.update";
  auto session = d["session"].to<JsonObject>();
  session["type"] = "realtime";
  session["output_modalities"].to<JsonArray>().add("audio");
  session["max_output_tokens"] = 1024;
  session["instructions"] = "You are Captain, a friendly voice assistant in a small handheld device. "
    "Answer naturally and concisely, usually in one to three sentences unless asked for detail. "
    "Speak in the user's language. Do not claim access to live information, tools, or actions you do not have.";
  auto input = session["audio"]["input"].to<JsonObject>();
  input["format"]["type"] = "audio/pcm";
  input["format"]["rate"] = SampleRate;
  input["turn_detection"] = nullptr;
  input["noise_reduction"]["type"] = "near_field";
  auto output = session["audio"]["output"].to<JsonObject>();
  output["format"]["type"] = "audio/pcm";
  output["format"]["rate"] = SampleRate;
  output["voice"] = config->voice;
  send(d);
}
void textEvent(uint8_t* payload, size_t length) {
  JsonDocument d;
  if (deserializeJson(d, payload, length)) { fail("Couldn't load the reply. Try New chat."); return; }
  const String type = d["type"] | "";
  if (type == "session.created") { configureSession(); return; }
  if (type == "session.updated") {
    shared.failed = false;
    shared.message("Hold OK to talk"); sessionAt = millis(); ++shared.sessions;
    shared.sessionReadyAt = sessionAt;
    shared.connection = Connection::Ready;
    Serial.println("VOICE_SESSION_READY"); return;
  }
  if (type == "response.created") {
    const uint32_t turn = String(d["response"]["metadata"]["turn"] | "0").toInt();
    String id = d["response"]["id"] | "";
    if (!gate.created(turn, id.c_str(), shared.epoch.load())) { cancel(id); return; }
    shared.responseDone = false;
  } else if (type == "response.output_item.added") {
    const String response = d["response_id"] | "";
    const String item = d["item"]["id"] | "";
    if (gate.accepts(response.c_str(), shared.epoch.load())) itemId = item;
    else if (item != interruptedItem) removeItem(item);
  } else if (type == "response.output_audio.delta") {
    const String response = d["response_id"] | "";
    const auto epoch = shared.epoch.load();
    if (!gate.accepts(response.c_str(), epoch)) return;
    itemId = d["item_id"] | "";
    const char* encoded = d["delta"] | "";
    const size_t size = strlen(encoded), capacity = size / 4 * 3 + 3;
    uint8_t* pcm = static_cast<uint8_t*>(ps_malloc(capacity));
    size_t written = 0;
    if (!pcm || mbedtls_base64_decode(pcm, capacity, &written,
          reinterpret_cast<const uint8_t*>(encoded), size) || (written & 1)) {
      free(pcm); fail("Couldn't play audio. Try New chat."); return;
    }
    xSemaphoreTake(shared.mutex, portMAX_DELAY);
    bool success = epoch != shared.epoch.load() || shared.output.push(pcm, written);
    if (epoch == shared.epoch.load() && success) {
      outputSamples += written / 2; shared.receivedSamples = outputSamples;
    }
    xSemaphoreGive(shared.mutex); free(pcm);
    if (!success) fail("Reply too long. Try New chat.");
  } else if (type == "response.done") {
    const String id = d["response"]["id"] | "";
    if (!gate.done(id.c_str(), shared.epoch.load())) return;
    shared.responseDone = true;
    const String status = d["response"]["status"] | "";
    if (status == "failed") {
      const String code = d["response"]["status_details"]["error"]["code"] | "api_error";
      Serial.printf("VOICE_API_ERROR %s\n", code.c_str());
      if (code.indexOf("quota") >= 0 || code.indexOf("billing") >= 0)
        fail("Add credit in OpenAI billing.");
      else if (code.indexOf("rate") >= 0) fail("Please wait, then press New chat.");
      else fail("Couldn't get a reply. Try New chat.");
    }
  } else if (type == "error") {
    const String code = d["error"]["code"] | "api_error";
    // A response can finish just before our cancellation reaches the server.
    if (code == "response_cancel_not_active") return;
    Serial.printf("VOICE_API_ERROR %s\n", code.c_str());
    if (code.indexOf("quota") >= 0 || code.indexOf("billing") >= 0)
      fail("Add credit in OpenAI billing.");
    else if (code.indexOf("invalid_api_key") >= 0) fail("Update API settings over USB.");
    else fail("Couldn't connect. Press New chat.");
  }
}
void onSocket(WStype_t type, uint8_t* payload, size_t length) {
  switch (type) {
    case WStype_CONNECTED:
      connected = true; connectionAt = millis();
      shared.message("Starting voice"); break;
    case WStype_DISCONNECTED:
      connected = false; capturing = false; fragments = "";
      gate.reset(shared.epoch.load()); itemId = ""; outputSamples = 0;
      shared.responseDone = true;
      if (!shared.failed) {
        shared.connection = Connection::Api;
        shared.message("Reconnecting voice");
      }
      Serial.printf("VOICE_DISCONNECTED %.*s\n", int(std::min(length, size_t(96))), payload ? reinterpret_cast<const char*>(payload) : ""); break;
    case WStype_TEXT: textEvent(payload, length); break;
    case WStype_FRAGMENT_TEXT_START:
      fragments = ""; fragments.concat(reinterpret_cast<const char*>(payload), length); break;
    case WStype_FRAGMENT:
    case WStype_FRAGMENT_FIN:
      if (fragments.length() + length > 131072) { fragments = ""; fail("Reply interrupted. Try New chat."); break; }
      fragments.concat(reinterpret_cast<const char*>(payload), length);
      if (type == WStype_FRAGMENT_FIN) {
        textEvent(reinterpret_cast<uint8_t*>(const_cast<char*>(fragments.c_str())), fragments.length());
        fragments = "";
      }
      break;
    case WStype_ERROR: Serial.println("VOICE_TRANSPORT_ERROR"); break;
    default: break;
  }
}
void openSocket() {
  socketStarted = true;
  connected = false; shared.connection = Connection::Api;
  shared.message("Starting voice");
  String path = "/v1/realtime?model=" + config->model;
  socket.beginSslWithBundle("api.openai.com", 443, path.c_str(), TrustBundle, sizeof(TrustBundle), "");
  // Let the library terminate the Authorization line exactly once.
  socket.setExtraHeaders("");
  socket.setAuthorization(("Bearer " + config->apiKey).c_str());
  socket.setReconnectInterval(5000);
  socket.enableHeartbeat(15000, 5000, 2);
  connectionAt = millis();
}
void command(const Command& c) {
  if (c.epoch != shared.epoch.load()) return;
  if (c.type == CommandType::Reset) {
    shared.failed = false; socket.disconnect(); gate.reset(c.epoch);
    itemId = interruptedItem = ""; outputSamples = 0; socketStarted = false; return;
  }
  if (!connected || shared.connection != Connection::Ready || shared.failed) return;
  switch (c.type) {
    case CommandType::Start: {
      if (gate.active) cancel(gate.response.c_str());
      interruptedItem = itemId;
      const uint32_t totalMs = outputSamples * 1000ull / SampleRate;
      if (itemId.length() && c.playedMs < totalMs) {
        JsonDocument d; d["type"] = "conversation.item.truncate";
        d["item_id"] = itemId; d["content_index"] = 0;
        d["audio_end_ms"] = std::min(c.playedMs, totalMs); send(d);
      }
      gate.reset(c.epoch); itemId = ""; outputSamples = 0;
      capturing = true; event("input_audio_buffer.clear"); break;
    }
    case CommandType::Audio: {
      if (!capturing) break;
      char encoded[FrameSamples * 8 / 3 + 8]; size_t length = 0;
      if (mbedtls_base64_encode(reinterpret_cast<uint8_t*>(encoded), sizeof(encoded), &length,
          reinterpret_cast<const uint8_t*>(c.pcm), c.count * sizeof(int16_t))) {
        fail("Recording paused. Press New chat."); break;
      }
      JsonDocument d; d["type"] = "input_audio_buffer.append"; d["audio"] = encoded; send(d); break;
    }
    case CommandType::Finish: {
      if (!capturing) break;
      capturing = false;
      if (c.playedMs < 120) { event("input_audio_buffer.clear"); shared.responseDone = true; break; }
      event("input_audio_buffer.commit");
      JsonDocument d; d["type"] = "response.create";
      d["response"]["metadata"]["turn"] = String(c.epoch);
      shared.responseDone = false; send(d); break;
    }
    case CommandType::TestSpeech: {
      capturing = false;
      JsonDocument d; d["type"] = "response.create";
      d["response"]["metadata"]["turn"] = String(c.epoch);
      d["response"]["instructions"] = "Say exactly: Captain is ready. Then stop.";
      shared.responseDone = false; send(d); break;
    }
    case CommandType::Abort:
      capturing = false; event("input_audio_buffer.clear"); break;
    default: break;
  }
}
}  // namespace

void networkTask(void* argument) {
  config = static_cast<Settings*>(argument);
  captain_wifi::begin(); socket.onEvent(onSocket);
  bool clockStarted = false;
  Command c;
  for (;;) {
    // This task owns Wi-Fi, the local portal and the API socket. Setup remains
    // available even when Wi-Fi, network time or the API cannot connect.
    if (shared.portalRequested) {
      if (!captain_wifi::portalActive()) {
        socket.disconnect(); socketStarted = false; capturing = false;
        gate.reset(shared.epoch.load()); shared.failed = false;
        if (!captain_wifi::startPortal()) {
          shared.portalRequested = false; shared.connection = Connection::Error;
          shared.message("Couldn't open Wi-Fi setup. Try again."); shared.failed = true;
        }
      }
      if (captain_wifi::portalActive()) captain_wifi::pollPortal();
      vTaskDelay(pdMS_TO_TICKS(2)); continue;
    }
    if (captain_wifi::portalActive()) {
      captain_wifi::stopPortal(); socketStarted = false; shared.failed = false;
    }
    if (shared.networksChanged.exchange(false)) {
      socket.disconnect(); socketStarted = false; captain_wifi::resetJoin();
    }
    if (!captain_wifi::join()) {
      if (socketStarted) { socket.disconnect(); socketStarted = false; }
      shared.connection = shared.networkCount ? Connection::Wifi : Connection::Setup;
      shared.message(shared.networkCount ? "Finding saved Wi-Fi" : "Hold both side buttons for Wi-Fi");
      vTaskDelay(pdMS_TO_TICKS(20)); continue;
    }
    if (!config->apiKey.length()) {
      shared.connection = Connection::Setup; shared.message("Connect USB to add your API key");
      vTaskDelay(pdMS_TO_TICKS(20)); continue;
    }
    if (!clockStarted) {
      configTime(0, 0, "time.cloudflare.com", "pool.ntp.org", "time.google.com"); clockStarted = true;
      Serial.println("VOICE_WIFI_CONNECTED");
    }
    // Certificate validation remains enabled; the network-time wait yields to
    // both the buttons and the setup request instead of blocking startup.
    if (time(nullptr) < 1735689600) {
      shared.connection = Connection::Clock; shared.message("Waiting for network time");
      vTaskDelay(pdMS_TO_TICKS(20)); continue;
    }
    // Bound each batch so receive events and the heartbeat are always serviced.
    for (int i = 0; i < 8 && xQueueReceive(shared.commands, &c, 0) == pdTRUE; ++i) command(c);
    if (shared.failed) {
      shared.connection = Connection::Error;
      if (connected) socket.disconnect();
    } else {
      if (!socketStarted) openSocket();
      socket.loop();
      if (!connected && millis() - connectionAt > 25000) shared.message("Check your API key and connection");
    }
    // A Realtime session has a 60 minute limit. Renew safely while idle.
    if (!shared.busy && shared.connection == Connection::Ready && millis() - sessionAt > 55 * 60 * 1000) {
      socket.disconnect(); openSocket();
    }
    vTaskDelay(pdMS_TO_TICKS(2));
  }
}
