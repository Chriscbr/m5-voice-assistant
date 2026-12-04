#include "AudioRing.h"
#include "TurnGate.h"
#include "ReadyCueGate.h"
#include "BoardStartup.h"
#include "UiFonts.h"
#include <array>
#include <cassert>
#include <deque>
#include <random>
#include <vector>
#include <cstdio>

struct FakeBus {
  std::array<std::array<uint8_t,256>,128> registers{};
  std::vector<std::pair<int,int>> resetEdges;
  int operations = 0, failAt = -1, elapsed = 0;
  bool read(uint8_t address, uint8_t reg, uint8_t* value) {
    if (++operations == failAt) return false;
    *value = registers[address][reg]; return true;
  }
  bool write(uint8_t address, uint8_t reg, uint8_t value) {
    if (++operations == failAt) return false;
    if (address == captain_board::Expander && reg == 0x05)
      resetEdges.push_back({elapsed, value & 1});
    registers[address][reg] = value; return true;
  }
  void pause(uint32_t ms) { elapsed += ms; }
};
struct DeferredBus : FakeBus {
  struct Write { uint8_t addr, reg, value; int at; };
  std::vector<Write> pending;
  bool write(uint8_t address, uint8_t reg, uint8_t value) {
    if (++operations == failAt) return false;
    pending.push_back({address, reg, value, elapsed + 1}); return true;
  }
  void pause(uint32_t ms) {
    elapsed += ms;
    for (auto it = pending.begin(); it != pending.end();) {
      if (it->at > elapsed) { ++it; continue; }
      registers[it->addr][it->reg] = it->value;
      if (it->addr == captain_board::Expander && it->reg == 0x05)
        resetEdges.push_back({elapsed, it->value & 1});
      it = pending.erase(it);
    }
  }
};
template<class Bus>
void checkStartup(Bus& bus) {
  assert(captain_board::prepareDisplay(bus));
  const auto& pm = bus.registers[captain_board::Pmic];
  const auto& io = bus.registers[captain_board::Expander];
  assert((pm[0x06] & 0x19) == 0x11);  // Peripheral rail and charging on; boost off.
  assert(pm[0x09] == 0 && pm[0x0a] == 0 && (pm[0x49]&1) && !(pm[0x4a]&1));
  assert(io[0x23] == 0 && io[0x1f] == 0 && io[0x20] == 0);
  assert((io[0x03]&1) && (io[0x05]&1));  // LCD reset released as an output.
  assert((io[0x04]&0x0c) == 0x0c && (io[0x06]&0x0c) == 0x08);
  assert(!(io[0x13]&1) && !(io[0x14]&0x0c)); // All LCD pins push-pull.
  assert(bus.resetEdges.front().second == 0 && bus.resetEdges.back().second == 1);
  assert(bus.resetEdges.back().first - bus.resetEdges.front().first >= 20);
  assert(bus.elapsed >= 50);
}
template<size_t P, size_t G>
void checkFont(const uint8_t (&pixels)[P], const ui_fonts::Glyph (&glyphs)[G]) {
  (void)pixels; assert(G == 95);
  for (const auto& g : glyphs) assert(g.offset + g.width * g.height <= P);
}

int main() {
  uint8_t storage[997]; AudioRing ring; ring.init(storage, sizeof(storage));
  std::deque<uint8_t> expected; std::mt19937 random(1349);
  for (int i = 0; i < 100000; ++i) {
    const size_t count = random() % 160;
    std::vector<uint8_t> buffer(count);
    if (random() & 1) {
      for (auto& byte : buffer) byte = random();
      const bool fits = count <= sizeof(storage) - expected.size();
      assert(ring.push(buffer.data(), count) == fits);
      if (fits) for (auto byte : buffer) expected.push_back(byte);
    } else {
      const size_t n = ring.pop(buffer.data(), count);
      assert(n == std::min(count, expected.size()));
      for (size_t j = 0; j < n; ++j) { assert(buffer[j] == expected.front()); expected.pop_front(); }
    }
    assert(ring.size() == expected.size());
    assert(ring.free() + ring.size() == sizeof(storage));
    if (i % 731 == 0) { ring.clear(); expected.clear(); }
  }
  TurnGate gate; gate.reset(1);
  assert(gate.created(1, "old", 1)); assert(gate.accepts("old", 1));
  // Physical press invalidates old audio immediately, before network cancellation.
  assert(!gate.accepts("old", 2)); assert(!gate.done("old", 2));
  gate.reset(2);
  assert(!gate.created(1, "late", 2));
  assert(gate.created(2, "new", 2));
  assert(!gate.done("old", 2)); assert(gate.active);
  assert(!gate.accepts("old", 2)); assert(gate.accepts("new", 2));
  assert(gate.done("new", 2)); assert(!gate.active);
  gate.reset(3); assert(!gate.accepts("new", 3));

  ReadyCueGate cue;
  assert(!cue.pending(0, true));
  assert(!cue.pending(1, false));
  assert(cue.pending(1, true));
  assert(cue.pending(1, true)); // A failed hardware start leaves the cue pending.
  cue.consume(1);
  assert(!cue.pending(1, true));
  cue.consume(2); // Busy/mute explicitly consumes the cue without sound.
  assert(!cue.pending(2, true));
  assert(cue.pending(3, true)); // A reconnected session gets a fresh cue.
  FakeBus cold; checkStartup(cold);
  DeferredBus delayed; checkStartup(delayed); assert(delayed.pending.empty());
  for (int state = 0; state < 100; ++state) {
    FakeBus bus;
    for (auto& device : bus.registers) for (auto& value : device) value = random();
    checkStartup(bus);
  }
  for (int failure = 1; failure <= cold.operations; ++failure) {
    FakeBus bus; bus.failAt = failure;
    assert(!captain_board::prepareDisplay(bus));
  }
  DeferredBus audio;
  audio.registers[captain_board::Expander][0x03] = 0x05;
  audio.registers[captain_board::Expander][0x13] = 0xff;
  assert(captain_board::prepareAudioPower(audio, false));
  assert((audio.registers[captain_board::Expander][0x03] & 0x15) == 0x15);
  assert(!(audio.registers[captain_board::Expander][0x05] & 0x10));
  assert(captain_board::prepareAudioPower(audio, true));
  assert(audio.registers[captain_board::Expander][0x05] & 0x10);
  for (int failure = 1; failure <= audio.operations / 2; ++failure) {
    DeferredBus broken; broken.failAt = failure;
    assert(!captain_board::prepareAudioPower(broken, true));
  }
  FakeBus codec;
  assert(!captain_board::speakerCodecReady(codec));
  auto& regs = codec.registers[captain_board::Codec];
  regs[0x01] = 0xb5; regs[0x02] = 0x18; regs[0x0d] = 1; regs[0x12] = 0;
  regs[0x13] = 0x10; regs[0x32] = 0xef; regs[0x37] = 8;
  assert(captain_board::speakerCodecReady(codec));
  regs[0x13] = 0; assert(!captain_board::speakerCodecReady(codec));
  checkFont(ui_fonts::Pixels14, ui_fonts::Glyphs14);
  checkFont(ui_fonts::Pixels16, ui_fonts::Glyphs16);
  checkFont(ui_fonts::Pixels24, ui_fonts::Glyphs24);
  puts("PASS: audio ring, interruption races, cold LCD/audio startup, I2C failures, ready-cue retry, font bounds");
}
