#include <M5Unified.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <WiFi.h>
#include <esp_system.h>
#include "Shared.h"
#include "Board.h"
#include "AssistantUI.h"
#include "ReadyChime.h"
#include "ReadyCueGate.h"
#include "ButtonChord.h"
#include "WifiStore.h"
#include "WifiQr.h"

Shared shared;
Settings settings;
M5Canvas screen(&M5.Display);
StaticQueue_t queueControl;
int16_t micBuffers[2][FrameSamples], playBuffers[3][PlaybackSamples];
std::atomic<bool> captureFailed{false};
std::atomic<bool> recording{false};
bool waiting = false, speakerRunning = false, micRunning = false;
bool diagnostic = false, virtualHold = false;
uint8_t playIndex = 0, volume = 80;
std::atomic<uint32_t> sentSamples{0};
std::atomic<float> captureLevel{0};
uint32_t recordAt = 0, lastDraw = 0, lastPlayTick = 0, drainAt = 0, renderMs = 0;
uint32_t enqueuedSamples = 0, heardSamples = 0, diagPeak = 0;
uint64_t diagSquares = 0;
float level = 0, visualLevel = 0, pulse = 0;
int preview = -1;
uint32_t previewUntil = 0;
String serialLine;
ReadyCueGate readyCue;
ButtonChord sideButtons;
bool readyChimePlaying = false;
uint32_t readyChimes = 0, chimeDrainAt = 0;
uint32_t chimeRetryAt = 0, chimeFailures = 0;
bool audioPrepared = false, lastSpeakerReady = false;
bool speakerWarming = false, speakerPrimed = false, warmupExpired = false;
uint32_t speakerWarmAt = 0, lastChimeAt = 0, readyScreenAt = 0, readyScreenSession = 0;
// Repeat clocked silence during connection setup so the codec's analog output
// has 1.2 seconds to settle before either the cue or the ready screen appears.
constexpr int16_t SpeakerWarmup[FrameSamples] = {};
int batteryLevel = -1, wifiRssi = -100;
int16_t batteryMv = 0;
bool charging = false, wifiConnected = false, boardPrepared = false, displayReady = false;
uint32_t lastTelemetry = 0;
const esp_reset_reason_t bootReason = esp_reset_reason();

void pollTelemetry() {
  if (millis() - lastTelemetry < 1000 && lastTelemetry) return;
  lastTelemetry = millis();
  batteryLevel = M5.Power.getBatteryLevel();
  batteryMv = M5.Power.getBatteryVoltage();
  charging = M5.Power.isCharging();
  wifiConnected = WiFi.status() == WL_CONNECTED;
  wifiRssi = wifiConnected ? WiFi.RSSI() : -100;
}

void captureFrame(int16_t* pcm);
void micReleased(void*, void* data, size_t) {
  if (recording.load() && !shared.failed) captureFrame(static_cast<int16_t*>(data));
}
bool enqueue(Command& c) {
  if (xQueueSend(shared.commands, &c, 0) == pdTRUE) return true;
  shared.message("Connection slowed. Press New chat."); shared.failed = true; return false;
}
uint32_t playedMs() {
  // Conservatively subtract up to 40 ms still in the I2S DMA pipeline.
  return (heardSamples > 960 ? heardSamples - 960 : 0) * 1000ull / SampleRate;
}
void stopAudio() {
  readyChimePlaying = false;
  speakerWarming = speakerPrimed = false;
  recording = false; virtualHold = false;
  if (micRunning) { M5.Mic.end(); micRunning = false; }
  if (speakerRunning) { M5.Speaker.end(); speakerRunning = false; }
}
void resetConversation() {
  stopAudio(); recording = waiting = diagnostic = false; virtualHold = false;
  warmupExpired = false; chimeRetryAt = 0;
  const uint32_t epoch = ++shared.epoch;
  shared.clearAudio(); shared.busy = false; shared.failed = false;
  xQueueReset(shared.commands);
  Command c{}; c.type = CommandType::Reset; c.epoch = epoch; enqueue(c);
  shared.connection = Connection::Api; shared.message("Starting a new chat");
  pulse = 1.f; preview = int(voice_ui::Mode::Reset); previewUntil = millis() + 650;
}
void requestWifiSetup(bool open) {
  stopAudio(); waiting = diagnostic = false; preview = -1;
  warmupExpired = false; chimeRetryAt = 0;
  ++shared.epoch; shared.clearAudio(); xQueueReset(shared.commands);
  shared.busy = false; shared.failed = false; shared.portalRequested = open;
  shared.connection = open ? Connection::Portal : Connection::Wifi;
  shared.message(open ? "Opening Wi-Fi setup" : "Joining Wi-Fi"); pulse = 1.f;
}
void startRecording(bool test = false) {
  if (recording || (!test && shared.connection != Connection::Ready)) return;
  const uint32_t played = playedMs();
  stopAudio();
  const uint32_t epoch = ++shared.epoch;
  shared.clearAudio(); xQueueReset(shared.commands);
  recording = true; waiting = false; diagnostic = test;
  shared.busy = true; shared.failed = false;
  sentSamples = 0; recordAt = millis(); captureFailed = false;
  enqueuedSamples = heardSamples = 0; diagPeak = 0; diagSquares = 0;
  if (!test) { Command c{}; c.type = CommandType::Start; c.epoch = epoch; c.playedMs = played; enqueue(c); }
  if (!M5.Mic.begin()) {
    shared.message("Microphone unavailable. Try New chat."); shared.failed = true; recording = false; shared.busy = false; return;
  }
  micRunning = true; M5.Mic.setBufferReleaseCallback(nullptr, micReleased);
  if (!M5.Mic.record(micBuffers[0], FrameSamples, SampleRate) ||
      !M5.Mic.record(micBuffers[1], FrameSamples, SampleRate)) {
    shared.message("Microphone unavailable. Try New chat."); shared.failed = true;
  }
  pulse = 1.f;
}
void finishRecording() {
  if (!recording) return;
  recording = false; virtualHold = false;
  if (micRunning) { M5.Mic.end(); micRunning = false; }
  if (diagnostic) {
    Serial.printf("VOICE_MIC_TEST {\"samples\":%lu,\"peak\":%lu,\"rms\":%.1f}\n",
      (unsigned long)sentSamples.load(), (unsigned long)diagPeak,
      sentSamples ? sqrt(double(diagSquares) / sentSamples.load()) : 0.);
    diagnostic = false; shared.busy = false; waiting = false;
  } else {
    Command c{}; c.type = CommandType::Finish; c.epoch = shared.epoch.load();
    c.playedMs = sentSamples * 1000ull / SampleRate; enqueue(c);
    waiting = c.playedMs >= 120; shared.responseDone = !waiting; shared.busy = waiting;
    Serial.printf("VOICE_TURN_SENT %lu ms\n", (unsigned long)c.playedMs);
  }
  pulse = .7f;
}
void captureFrame(int16_t* pcm) {
  // Runs on M5Unified's capture task. Copy and requeue without waiting for UI or Wi-Fi.
  double squares = 0;
  for (size_t n = 0; n < FrameSamples; ++n) {
    const int32_t v = pcm[n]; squares += v * v;
    if (diagnostic) diagPeak = std::max(diagPeak, uint32_t(abs(v)));
  }
  captureLevel = std::min(1., sqrt(squares / FrameSamples) / 7000.);
  if (diagnostic) diagSquares += uint64_t(squares);
  else {
    Command c{}; c.type = CommandType::Audio; c.epoch = shared.epoch.load(); c.count = FrameSamples;
    memcpy(c.pcm, pcm, sizeof(c.pcm));
    if (xQueueSend(shared.commands, &c, 0) != pdTRUE) { captureFailed = true; shared.failed = true; return; }
  }
  sentSamples += FrameSamples;
  if (recording.load() && !M5.Mic.record(pcm, FrameSamples, SampleRate) && recording.load()) { captureFailed = true; shared.failed = true; }
}
void pollPlayback() {
  if (recording) return;
  uint32_t now = millis();
  if (speakerRunning) {
    heardSamples = std::min(enqueuedSamples, heardSamples + (now - lastPlayTick) * (SampleRate / 1000));
    lastPlayTick = now;
  }
  xSemaphoreTake(shared.mutex, portMAX_DELAY);
  const size_t available = shared.output.size();
  xSemaphoreGive(shared.mutex);
  if (available && !speakerRunning) {
    lastSpeakerReady = captain_board::beginSpeaker();
    if (!lastSpeakerReady) { shared.message("Audio unavailable. Try New chat."); shared.failed = true; return; }
    speakerRunning = true; M5.Speaker.setVolume(volume);
    enqueuedSamples = heardSamples = 0; lastPlayTick = now;
  }
  if (speakerRunning && M5.Speaker.isPlaying(0) < 2 &&
      (available >= PlaybackSamples * 2 || (available && shared.responseDone))) {
    xSemaphoreTake(shared.mutex, portMAX_DELAY);
    size_t bytes = shared.output.pop(reinterpret_cast<uint8_t*>(playBuffers[playIndex]), PlaybackSamples * 2);
    xSemaphoreGive(shared.mutex);
    double squares = 0;
    for (size_t n = 0; n < bytes / 2; ++n) { const int32_t v = playBuffers[playIndex][n]; squares += v * v; }
    level = bytes ? std::min(1., sqrt(squares / (bytes / 2)) / 9000.) : 0;
    if (!M5.Speaker.playRaw(playBuffers[playIndex], bytes / 2, SampleRate, false, 1, 0)) {
      shared.message("Audio unavailable. Try New chat."); shared.failed = true; return;
    }
    enqueuedSamples += bytes / 2; playIndex = (playIndex + 1) % 3; drainAt = now;
  }
  if (speakerRunning && M5.Speaker.isPlaying()) drainAt = now;
  if (waiting && shared.responseDone && !available &&
      (!speakerRunning || (!M5.Speaker.isPlaying() && now - drainAt > 50))) {
    waiting = false; shared.busy = false; heardSamples = enqueuedSamples; level = 0;
    Serial.println("VOICE_PLAYBACK_DONE");
  }
}

void pollReadyChime() {
  const auto connection = shared.connection.load();
  const bool ready = connection == Connection::Ready;
  if (readyChimePlaying) {
    if (!ready) { stopAudio(); return; }
    if (M5.Speaker.isPlaying(1)) chimeDrainAt = millis();
    else if (millis() - chimeDrainAt > 50) {
      readyChimePlaying = false;
      if (!recording && !waiting && speakerRunning) { M5.Speaker.end(); speakerRunning = false; }
      Serial.println("VOICE_READY_CHIME_DONE");
    }
  }
  const auto session = shared.sessions.load();
  if (!volume || recording || waiting) {
    if (ready) readyCue.consume(session);
    if (speakerWarming && !recording && !waiting) stopAudio();
    return;
  }
  if (shared.failed || shared.portalRequested || connection == Connection::Portal ||
      connection == Connection::Setup || connection == Connection::Error) {
    if (speakerWarming) stopAudio();
    return;
  }
  if (ready && !readyCue.pending(session, true)) return;
  // Avoid leaving silent playback running indefinitely on a bad network.
  // If connection eventually succeeds, warm up again before presenting ready.
  if (!ready && (warmupExpired || (speakerWarming && millis() - speakerWarmAt > 30000))) {
    if (speakerWarming) stopAudio();
    warmupExpired = true; return;
  }
  if (chimeRetryAt && int32_t(millis() - chimeRetryAt) < 0) return;
  if (!speakerWarming) {
    lastSpeakerReady = captain_board::beginSpeaker();
    if (!lastSpeakerReady) {
      ++chimeFailures; chimeRetryAt = millis() + 1000;
      Serial.println("VOICE_READY_CHIME_RETRY"); return;
    }
    speakerRunning = true; M5.Speaker.setVolume(volume);
    if (!M5.Speaker.playRaw(SpeakerWarmup, sizeof(SpeakerWarmup) / sizeof(SpeakerWarmup[0]), SampleRate, false, 0, 1, true)) {
      ++chimeFailures; chimeRetryAt = millis() + 1000;
      Serial.println("VOICE_READY_CHIME_RETRY"); M5.Speaker.end(); speakerRunning = false; return;
    }
    speakerWarming = true; speakerPrimed = false; speakerWarmAt = millis(); chimeRetryAt = 0;
    Serial.println("VOICE_SPEAKER_WARMUP");
  }
  if (!speakerPrimed && millis() - speakerWarmAt >= 1200) {
    speakerPrimed = true;
    Serial.println("VOICE_SPEAKER_WARM");
  }
  if (!ready || !speakerPrimed) return;
  if (!M5.Speaker.playRaw(ReadyChime, ReadyChimeSamples, SampleRate, false, 1, 1, true)) {
    ++chimeFailures; chimeRetryAt = millis() + 1000;
    Serial.println("VOICE_READY_CHIME_RETRY"); stopAudio(); return;
  }
  speakerWarming = speakerPrimed = warmupExpired = false;
  readyCue.consume(session);
  chimeRetryAt = 0;
  readyChimePlaying = true; chimeDrainAt = millis(); ++readyChimes; pulse = 1.f;
  lastPlayTick = lastChimeAt = millis();
  Serial.println("VOICE_READY_CHIME");
}

bool validIdentifier(const String& text) {
  if (!text.length() || text.length() > 80) return false;
  for (size_t i = 0; i < text.length(); ++i)
    if (!isalnum(text[i]) && text[i] != '-' && text[i] != '_' && text[i] != '.') return false;
  return true;
}
void loadSettings() {
  Preferences p; p.begin("captain-voice", true);
  settings.apiKey = p.getString("api_key"); settings.model = p.getString("model", "gpt-realtime");
  settings.voice = p.getString("voice", "marin"); volume = p.getUChar("volume", 80); p.end();
  wifi_profiles::List profiles; wifi_store::load(profiles);
}
void status() {
  JsonDocument d;
  d["configured"] = settings.apiKey.length() > 0 && shared.networkCount > 0;
  d["connection"] = int(shared.connection.load()); d["recording"] = recording.load(); d["waiting"] = waiting;
  d["firmware"] = "0.3.4"; d["boot_reason"] = int(bootReason); d["uptime_ms"] = millis();
  d["saved_networks"] = shared.networkCount.load(); d["wifi_setup"] = shared.portalActive.load();
  d["wifi_setup_requested"] = shared.portalRequested.load(); d["wifi_setup_clients"] = shared.portalClients.load();
  d["wifi_setup_url"] = captain_portal::Url; d["wifi_setup_name_ready"] = shared.portalNameReady.load();
  d["startup_attempts"] = captain_board::bootReport.attempts;
  d["startup_error_addr"] = captain_board::bootReport.address;
  d["startup_error_reg"] = captain_board::bootReport.reg;
  d["ioe_revision"] = captain_board::readRegister(captain_board::Expander, 0x02);
  d["ioe_alt_revision"] = captain_board::readRegister(0x6f, 0x02);
  d["ioe_mode"] = captain_board::readRegister(captain_board::Expander, 0x04);
  d["ioe_output"] = captain_board::readRegister(captain_board::Expander, 0x06);
  d["ioe_input"] = captain_board::readRegister(captain_board::Expander, 0x08);
  d["ioe_pwm"] = captain_board::readRegister(captain_board::Expander, 0x20);
  d["pmic_power"] = captain_board::readRegister(captain_board::Pmic, 0x06);
  d["board_prepared"] = boardPrepared; d["display_ready"] = displayReady;
  d["battery_percent"] = batteryLevel; d["battery_mv"] = batteryMv; d["charging"] = charging;
  d["wifi_connected"] = wifiConnected; d["wifi_rssi"] = wifiRssi;
  d["ready_chimes"] = readyChimes; d["ready_chime_playing"] = readyChimePlaying;
  d["ready_chime_failures"] = chimeFailures; d["audio_prepared"] = audioPrepared;
  d["speaker_warming"] = speakerWarming; d["speaker_primed"] = speakerPrimed;
  d["session_ready_ms"] = shared.sessionReadyAt.load(); d["ready_chime_ms"] = lastChimeAt;
  d["ready_screen_ms"] = readyScreenAt; d["ready_screen_session"] = readyScreenSession;
  d["last_speaker_ready"] = lastSpeakerReady;
  d["audio_power_mode"] = captain_board::readRegister(captain_board::Expander, 0x03);
  d["audio_power_output"] = captain_board::readRegister(captain_board::Expander, 0x05);
  d["audio_power_input"] = captain_board::readRegister(captain_board::Expander, 0x07);
  d["volume_notches"] = voice_ui::volumeNotches(volume);
  d["volume"] = volume; d["heap_free"] = ESP.getFreeHeap(); d["psram_free"] = ESP.getFreePsram();
  d["mic_samples"] = sentSamples.load(); d["received_samples"] = shared.receivedSamples.load();
  d["played_samples"] = heardSamples; d["render_ms"] = renderMs; d["sessions"] = shared.sessions.load();
  d["model"] = settings.model; d["voice"] = settings.voice;
  char message[96]; xSemaphoreTake(shared.mutex, portMAX_DELAY);
  strlcpy(message, shared.notice, sizeof(message)); xSemaphoreGive(shared.mutex);
  d["message"] = message;
  Serial.print("VOICE_STATUS "); serializeJson(d, Serial); Serial.println();
}
void serialCommand() {
  if (!serialLine.length()) return;
  JsonDocument d;
  if (deserializeJson(d, serialLine)) { Serial.println("VOICE_ERROR Invalid command"); return; }
  const String op = d["op"] | "";
  if (op == "configure") {
    String ssid = d["ssid"] | "";
    String password = d["password"] | "";
    String key = d["api_key"] | settings.apiKey;
    String model = d["model"] | settings.model;
    String voice = d["voice"] | settings.voice;
    if (!wifi_profiles::validName(ssid.c_str()) || !wifi_profiles::validPassword(password.c_str()) ||
        !key.startsWith("sk-") || key.length() > 512 || !validIdentifier(model) || !validIdentifier(voice)) {
      Serial.println("VOICE_ERROR Invalid configuration"); return;
    }
    Preferences p;
    bool ok = p.begin("captain-voice", false);
    if (ok) {
      ok = p.putString("api_key", key) > 0 && p.putString("model", model) > 0 && p.putString("voice", voice) > 0;
      p.end();
    }
    if (ok) ok = wifi_store::provision(ssid.c_str(), password.c_str());
    if (!ok) { Serial.println("VOICE_ERROR Settings write failed"); return; }
    Serial.println("VOICE_CONFIGURED"); Serial.flush(); delay(150); ESP.restart();
  } else if (op == "status") status();
  else if (op == "wifi_setup") requestWifiSetup(true);
  else if (op == "wifi_done") requestWifiSetup(false);
  else if (op == "networks" || op == "network_save" || op == "network_forget" || op == "network_prefer") {
    wifi_profiles::List profiles; JsonDocument response;
    if (op == "networks") {
      if (!wifi_store::load(profiles)) { Serial.println("VOICE_ERROR Couldn't read networks"); return; }
    } else {
      const auto result = wifi_store::mutate(op == "network_save" ? "save" : op == "network_forget" ? "forget" : "prefer",
          d.as<JsonVariantConst>(), profiles);
      if (result != wifi_profiles::Result::Ok) { Serial.print("VOICE_ERROR "); Serial.println(wifi_profiles::message(result)); return; }
    }
    wifi_profiles::encode(response,profiles,false); Serial.print("VOICE_NETWORKS "); serializeJson(response,Serial); Serial.println();
  }
  else if (op == "reboot") { Serial.println("VOICE_REBOOTING"); Serial.flush(); delay(100); ESP.restart(); }
  else if (op == "reset" && !shared.portalRequested) resetConversation();
  else if (op == "press") { virtualHold = true; startRecording(); }
  else if (op == "release") { virtualHold = false; finishRecording(); }
  else if (op == "mic_test") {
    if (recording || waiting) Serial.println("VOICE_ERROR Device busy");
    else startRecording(true);
  } else if (op == "speak_test") {
    if (shared.connection != Connection::Ready) { Serial.println("VOICE_ERROR Not connected"); return; }
    uint32_t played = playedMs(); stopAudio(); ++shared.epoch; shared.clearAudio();
    xQueueReset(shared.commands); recording = diagnostic = false; waiting = true;
    enqueuedSamples = heardSamples = 0; shared.busy = true; shared.responseDone = false;
    Command c{}; c.type = CommandType::Start; c.epoch = shared.epoch.load(); c.playedMs = played; enqueue(c);
    c.type = CommandType::TestSpeech; enqueue(c); Serial.println("VOICE_SPEAK_TEST");
  }
  else if (op == "tone") {
    if (recording || waiting) { Serial.println("VOICE_ERROR Device busy"); return; }
    lastSpeakerReady = captain_board::beginSpeaker();
    if (!lastSpeakerReady) { Serial.println("VOICE_ERROR Speaker initialization failed"); return; }
    speakerRunning = true; M5.Speaker.setVolume(volume);
    M5.Speaker.tone(660, 180); Serial.println("VOICE_TONE");
  } else if (op == "preview") {
    String state = d["state"] | "idle";
    preview = int(state == "listening" ? voice_ui::Mode::Listening : state == "speaking" ? voice_ui::Mode::Speaking :
      state == "thinking" ? voice_ui::Mode::Thinking : state == "offline" ? voice_ui::Mode::Connecting : voice_ui::Mode::Ready);
    previewUntil = millis() + 5000;
  } else if (op == "capture") {
    Serial.printf("VOICE_SCREEN %u\n", 240 * 240 * 2);
    Serial.write(static_cast<const uint8_t*>(screen.getBuffer()), 240 * 240 * 2); Serial.println();
  } else Serial.println("VOICE_ERROR Unknown command");
}
void pollSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') { serialCommand(); serialLine = ""; }
    else if (c != '\r') {
      if (serialLine.length() < 4096) serialLine += c;
      else { serialLine = ""; Serial.println("VOICE_ERROR Command too long"); }
    }
  }
}
void draw() {
  const auto drawStarted = millis();
  const auto connection = shared.connection.load();
  voice_ui::State state;
  const bool portal = shared.portalActive.load();
  const bool startingAudio = connection == Connection::Ready && volume && !recording && !waiting &&
      readyCue.pending(shared.sessions.load(), true);
  state.mode = recording ? voice_ui::Mode::Listening :
      waiting && speakerRunning && (M5.Speaker.isPlaying() || !shared.responseDone) ? voice_ui::Mode::Speaking :
      waiting ? voice_ui::Mode::Thinking : startingAudio ? voice_ui::Mode::Connecting :
      connection == Connection::Ready ? voice_ui::Mode::Ready :
      connection == Connection::Setup ? voice_ui::Mode::Setup :
      connection == Connection::Error ? voice_ui::Mode::Error : voice_ui::Mode::Connecting;
  if (portal) state.mode = voice_ui::Mode::WifiSetup;
  if (preview >= 0 && int32_t(previewUntil - millis()) > 0) state.mode = voice_ui::Mode(preview);
  else preview = -1;
  visualLevel += (level - visualLevel) * .22f; pulse *= .86f;
  state.seconds = millis() / 1000.f; state.amplitude = preview >= 0 ? .55f : visualLevel; state.pulse = pulse;
  state.battery = batteryLevel; state.charging = charging;
  state.wifi = wifiConnected; state.rssi = wifiRssi; state.volume = volume;
  char message[96];
  xSemaphoreTake(shared.mutex, portMAX_DELAY);
  strlcpy(message, shared.notice, sizeof(message)); xSemaphoreGive(shared.mutex);
  state.detail = startingAudio ? "Starting audio" : message;
  char setupSsid[33], setupPassword[11];
  xSemaphoreTake(shared.mutex, portMAX_DELAY);
  strlcpy(setupSsid, shared.portalSsid, sizeof(setupSsid)); strlcpy(setupPassword, shared.portalPassword, sizeof(setupPassword));
  xSemaphoreGive(shared.mutex);
  char setupQr[256] = {};
  wifi_qr::make(setupQr,sizeof(setupQr),setupSsid,setupPassword);
  state.setupQr = setupQr;
  if (state.mode == voice_ui::Mode::Ready && readyScreenSession != shared.sessions.load()) {
    readyScreenSession = shared.sessions.load(); readyScreenAt = millis();
  }
  voice_ui::draw(screen, state);
  screen.pushSprite(0, 0); renderMs = millis() - drawStarted;
}
void setup() {
  Serial.setRxBufferSize(4096); Serial.setTxBufferSize(1024); Serial.begin(115200);
  Serial.printf("VOICE_BOOT 0.3.4 reset=%d\n", int(bootReason));
  boardPrepared = captain_board::prepare();
  Serial.printf("VOICE_POWER_READY %d\n", boardPrepared);
  auto cfg = M5.config(); cfg.internal_mic = true; cfg.internal_spk = true;
  cfg.fallback_board = m5::board_t::board_M5ChainCaptain; cfg.output_power = false;
  cfg.internal_imu = false; cfg.internal_rtc = false;
  M5.begin(cfg);
  Serial.printf("VOICE_DISPLAY_INIT %d %d\n", M5.Display.width(), M5.Display.height());
  M5.Display.setRotation(0);
  screen.setColorDepth(16); screen.setPsram(true); screen.createSprite(240, 240); screen.setSwapBytes(true);
  auto* storage = static_cast<uint8_t*>(ps_malloc(OutputCapacity));
  auto* queueStorage = static_cast<uint8_t*>(ps_malloc(sizeof(Command) * 96));
  if (!storage || !queueStorage || !screen.getBuffer()) {
    M5.Display.fillScreen(0); M5.Display.setTextColor(0xFFFFFFU); M5.Display.drawString("PSRAM required", 20, 100);
    Serial.println("VOICE_FATAL PSRAM allocation failed"); for (;;) delay(1000);
  }
  shared.mutex = xSemaphoreCreateMutex(); shared.profileMutex = xSemaphoreCreateMutex(); shared.output.init(storage, OutputCapacity);
  shared.commands = xQueueCreateStatic(96, sizeof(Command), queueStorage, &queueControl);
  auto speakerCfg = M5.Speaker.config(); speakerCfg.sample_rate = SampleRate;
  speakerCfg.dma_buf_len = 120; speakerCfg.dma_buf_count = 4; M5.Speaker.config(speakerCfg);
  auto micCfg = M5.Mic.config(); micCfg.sample_rate = SampleRate; M5.Mic.config(micCfg);
  // The ES8311 shares an audio path: explicitly switch mic/speaker for PTT.
  M5.Mic.end(); M5.Speaker.end();
  loadSettings(); pollTelemetry();
  displayReady = captain_board::finishDisplay();
  Serial.printf("VOICE_DISPLAY_READY %d\n", displayReady);
  audioPrepared = captain_board::prepareAudio();
  Serial.printf("VOICE_AUDIO_POWER_READY %d\n", audioPrepared);
  if (M5.getBoard() != m5::board_t::board_M5ChainCaptain) Serial.println("VOICE_WARNING Unexpected board");
  draw();
  if (xTaskCreatePinnedToCore(networkTask, "realtime", 16384, &settings, 1, nullptr, 0) != pdPASS) {
    shared.message("Please restart the device."); shared.failed = true;
  }
}
void loop() {
  M5.update(); pollSerial(); pollTelemetry();
  const auto sides = sideButtons.update(millis(), M5.BtnB.isPressed(), M5.BtnC.isPressed());
  if (sides.setup) requestWifiSetup(!shared.portalRequested.load());
  if (sides.left && !shared.portalRequested) resetConversation();
  if (sides.right && !shared.portalRequested) {
    volume = voice_ui::nextVolume(volume);
    M5.Speaker.setVolume(volume); pulse = .8f;
    Preferences p; if (p.begin("captain-voice", false)) { p.putUChar("volume", volume); p.end(); }
  }
  if (M5.BtnA.wasPressed()) {
    if (shared.portalRequested || shared.portalActive) requestWifiSetup(false);
    else startRecording();
  }
  if (recording) level = captureLevel.load();
  if (recording && ((M5.BtnA.wasReleased() && !virtualHold && !diagnostic) ||
      (diagnostic && millis() - recordAt > 2000) || millis() - recordAt > MaxRecordMs)) finishRecording();
  if (captureFailed.exchange(false)) shared.message("Recording paused. Press New chat.");
  if ((recording || waiting) && (shared.failed || (!diagnostic && shared.connection != Connection::Ready))) {
    stopAudio(); recording = waiting = diagnostic = false; shared.busy = false;
    ++shared.epoch; shared.clearAudio(); xQueueReset(shared.commands);
  }
  pollReadyChime();
  if (!shared.failed) pollPlayback();
  if (millis() - lastDraw >= 33) { lastDraw = millis(); draw(); }
  delay(1);
}
