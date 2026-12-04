#pragma once
#include <cstdint>

namespace captain_board {
constexpr uint8_t Pmic = 0x6e, Expander = 0x4f;
constexpr uint8_t Codec = 0x18;

// Bus supplies read(address, register, &value), write(address, register, value),
// and pause(milliseconds). Keeping the sequence portable lets the cold-state
// power/reset behavior be checked without connecting real I2C peripherals.
template <class Bus>
bool writeAndWait(Bus& bus, uint8_t address, uint8_t reg, uint8_t value) {
  if (!bus.write(address, reg, value)) return false;
  // IOE1 firmware needs >=500 us to apply a register write. Reading a mode
  // register immediately can lose a preceding change to a different pin.
  bus.pause(1);
  return true;
}
template <class Bus>
bool update(Bus& bus, uint8_t address, uint8_t reg, uint8_t clear, uint8_t set) {
  uint8_t value;
  return bus.read(address, reg, &value) && writeAndWait(bus, address, reg, (value & ~clear) | set);
}
template <class Bus>
bool output(Bus& bus, uint8_t pin, bool high) {
  const uint8_t index = pin - 1, bank = index / 8, bit = 1u << (index % 8);
  // Establish a push-pull output and its latch, including the backlight pin.
  return update(bus, Expander, 0x13 + bank, bit, 0) &&
         update(bus, Expander, 0x03 + bank, 0, bit) &&
         update(bus, Expander, 0x05 + bank, bit, high ? bit : 0);
}
template <class Bus>
bool prepareAudioPower(Bus& bus, bool enabled) {
  // Audio power is IOE1 pin 5. Establish its drive/direction explicitly;
  // changing only its output latch does not power the codec from a cold state.
  if (!output(bus, 5, enabled)) return false;
  bus.pause(10);
  uint8_t mode = 0, drive = 0, latch = 0;
  return bus.read(Expander, 0x03, &mode) && bus.read(Expander, 0x13, &drive) &&
         bus.read(Expander, 0x05, &latch) && (mode & 0x10) && !(drive & 0x10) &&
         bool(latch & 0x10) == enabled;
}
template <class Bus>
bool speakerCodecReady(Bus& bus) {
  // M5Unified's Chain Captain callback ignores codec I2C errors. Check the
  // clock, analog power and DAC settings before considering playback ready.
  static constexpr uint8_t expected[][2] = {
    {0x01, 0xb5}, {0x02, 0x18}, {0x0d, 0x01}, {0x12, 0x00},
    {0x13, 0x10}, {0x32, 0xef}, {0x37, 0x08}
  };
  for (const auto& reg : expected) {
    uint8_t actual = 0;
    if (!bus.read(Codec, reg[0], &actual) || actual != reg[1]) return false;
  }
  return true;
}
template <class Bus>
bool prepareDisplay(Bus& bus) {
  // Enable the board's peripheral rail before M5GFX touches the LCD. PM1
  // PWR_CFG is reset by hardware reset/download events (official M5PM1 map).
  if (!writeAndWait(bus, Pmic, 0x09, 0) || !writeAndWait(bus, Pmic, 0x0a, 0) ||
      !update(bus, Pmic, 0x06, 0x08, 0x11) ||
      !update(bus, Pmic, 0x49, 0, 0x01) || // single power click does not reset
      !update(bus, Pmic, 0x4a, 0x01, 0))  // double power click shuts down
    return false;
  bus.pause(10);
  if (!writeAndWait(bus, Expander, 0x23, 0) ||
      !writeAndWait(bus, Expander, 0x1f, 0) || !writeAndWait(bus, Expander, 0x20, 0) ||
      !output(bus, 11, false) || !output(bus, 12, false) || !output(bus, 1, false))
    return false;
  bus.pause(10);
  if (!output(bus, 12, true)) return false;
  bus.pause(10);
  if (!output(bus, 1, true)) return false;
  bus.pause(20);
  uint8_t mode = 0, latch = 0;
  return bus.read(Expander, 0x04, &mode) && bus.read(Expander, 0x06, &latch) &&
         (mode & 0x0c) == 0x0c && (latch & 0x08) != 0;
}
} // namespace captain_board
