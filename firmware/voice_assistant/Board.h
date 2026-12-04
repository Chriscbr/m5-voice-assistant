#pragma once
#include <M5Unified.h>
#include <utility/M5IOE1_Class.hpp>
#include "BoardStartup.h"

namespace captain_board {
struct BootReport {
  uint32_t attempts = 0;
  uint8_t address = 0, reg = 0;
  bool write = false;
};
inline BootReport bootReport;
struct HardwareBus {
  BootReport* report = nullptr;
  bool read(uint8_t addr, uint8_t reg, uint8_t* value) {
    bool ok = M5.In_I2C.readRegister(addr, reg, value, 1, 100000);
    if (!ok && report) { report->address = addr; report->reg = reg; report->write = false; }
    return ok;
  }
  bool write(uint8_t addr, uint8_t reg, uint8_t value) {
    bool ok = M5.In_I2C.writeRegister8(addr, reg, value, 100000);
    if (!ok && report) { report->address = addr; report->reg = reg; report->write = true; }
    return ok;
  }
  void pause(uint32_t ms) { delay(ms); }
};
inline int readRegister(uint8_t addr, uint8_t reg) {
  uint8_t value = 0; HardwareBus bus;
  return bus.read(addr, reg, &value) ? value : -1;
}
inline bool prepare() {
  // Match M5GFX/M5Unified's internal port; port 0 is reserved for Grove.
  if (!M5.In_I2C.begin(I2C_NUM_1, 3, 2)) return false;
  HardwareBus bus{&bootReport};
  const auto started = millis();
  do {
    ++bootReport.attempts;
    // An address-only START wakes IOE1. Allow its MCU to settle before data.
    M5.In_I2C.start(Expander, false, 100000); M5.In_I2C.stop(); delay(10);
    if (prepareDisplay(bus)) return true;
    delay(100);
  } while (millis() - started < 5000);
  return false;
}
inline bool finishDisplay() {
  HardwareBus bus;
  auto& expander = static_cast<m5::M5IOE1_Class&>(M5.getIOExpander(0));
  expander.begin();
  // Re-establish LCD pins with write settling after the library's own setup.
  bool ok = output(bus, 1, true);
  ok = output(bus, 12, true) && ok;
  ok = output(bus, 11, true) && ok;
  ok = update(bus, Expander, 0x03, 0x04, 0) && ok; // Charge input, pin 3.
  ok = update(bus, Expander, 0x09, 0, 0x04) && ok; // Charge input pull-up.
  M5.Display.setBrightness(195);
  delay(1);
  const int mode = readRegister(Expander, 0x04), latch = readRegister(Expander, 0x06);
  return ok && mode >= 0 && latch >= 0 && (mode & 0x0c) == 0x0c &&
      (latch & 0x0c) == 0x0c && M5.Display.width() == 240 && M5.Display.height() == 240;
}
inline bool prepareAudio() {
  HardwareBus bus;
  return prepareAudioPower(bus, false);
}
inline bool beginSpeaker() {
  HardwareBus bus;
  if (prepareAudioPower(bus, true) && M5.Speaker.begin() && speakerCodecReady(bus)) return true;
  M5.Speaker.end();
  return false;
}
} // namespace captain_board
