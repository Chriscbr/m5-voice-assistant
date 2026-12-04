#pragma once
#include <Arduino.h>
#include <atomic>
#include "AudioRing.h"

constexpr uint32_t SampleRate = 24000;
constexpr size_t FrameSamples = 480;  // 20 ms, signed PCM16 mono.
constexpr size_t PlaybackSamples = 1920;  // 80 ms blocks tolerate full-screen redraws.
constexpr size_t OutputCapacity = 3 * 1024 * 1024;
constexpr uint32_t MaxRecordMs = 30000;

enum class Connection : uint8_t { Setup, Wifi, Clock, Api, Ready, Error, Portal };
enum class CommandType : uint8_t { Start, Audio, Finish, Reset, Abort, TestSpeech };
struct Command {
  CommandType type;
  uint32_t epoch;
  uint32_t playedMs;
  uint16_t count;
  int16_t pcm[FrameSamples];
};
struct Settings { String apiKey, model, voice; };
struct Shared {
  SemaphoreHandle_t mutex;
  SemaphoreHandle_t profileMutex;
  QueueHandle_t commands;
  AudioRing output;
  std::atomic<uint32_t> epoch{1};
  std::atomic<Connection> connection{Connection::Setup};
  std::atomic<bool> responseDone{true}, failed{false}, busy{false};
  std::atomic<uint32_t> receivedSamples{0}, sessions{0};
  std::atomic<uint32_t> sessionReadyAt{0};
  std::atomic<bool> portalRequested{false}, portalActive{false}, networksChanged{false};
  std::atomic<bool> portalNameReady{false};
  std::atomic<uint8_t> networkCount{0}, portalClients{0};
  char portalSsid[33] = {}, portalPassword[11] = {};
  char notice[96] = "Run make provision over USB";
  void message(const char* text) {
    xSemaphoreTake(mutex, portMAX_DELAY);
    strlcpy(notice, text, sizeof(notice));
    xSemaphoreGive(mutex);
  }
  void clearAudio() {
    xSemaphoreTake(mutex, portMAX_DELAY); output.clear(); xSemaphoreGive(mutex);
    receivedSamples = 0; responseDone = true;
  }
};
extern Shared shared;
void networkTask(void* settings);
