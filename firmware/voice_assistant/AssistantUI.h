#pragma once
#include <M5GFX.h>
#include <algorithm>
#include <cmath>
#include "UiFonts.h"
#include "PortalAddress.h"

namespace voice_ui {
enum class Mode { Ready, Listening, Thinking, Speaking, Connecting, Setup, Error, Reset, WifiSetup };
struct State {
  Mode mode = Mode::Connecting;
  float seconds = 0, amplitude = 0, pulse = 0;
  int battery = -1, rssi = -100;
  bool charging = false, wifi = false;
  uint8_t volume = 0;
  const char* detail = "";
  const char* setupQr = "";
};
constexpr uint32_t Background = 0xF5F3FFU, Ink = 0x575780U, Outline = 0x8580B6U;
constexpr uint32_t Muted = 0xBDB8D5U, Surface = 0xFFFEFFU;
inline const ui_fonts::Glyph& glyph(const ui_fonts::Font& font, char value) {
  const unsigned char code = static_cast<unsigned char>(value);
  return font.glyphs[(code >= 32 && code <= 126 ? code : '?') - 32];
}
inline int textWidth(const ui_fonts::Font& font, const char* text) {
  int width = 0;
  for (; *text; ++text) width += glyph(font, *text).advance;
  return width;
}
inline void text(M5Canvas& canvas, const ui_fonts::Font& font, const char* value,
                 int centerX, int centerY, uint32_t foreground, uint32_t background) {
  int top = 0, bottom = 0;
  for (const char* p = value; *p; ++p) {
    const auto& g = glyph(font, *p);
    top = std::min(top, int(g.y)); bottom = std::max(bottom, int(g.y) + int(g.height));
  }
  int x = centerX - textWidth(font, value) / 2;
  const int baseline = centerY - (top + bottom) / 2;
  for (const char* p = value; *p; ++p) {
    const auto& g = glyph(font, *p);
    if (g.width && g.height)
      canvas.pushGrayscaleImage(x + g.x, baseline + g.y, g.width, g.height, font.pixels + g.offset,
        lgfx::color_depth_t::grayscale_8bit, foreground, background);
    x += g.advance;
  }
}
inline int volumeNotches(uint8_t value) {
  return value == 0 ? 0 : value <= 48 ? 1 : value <= 96 ? 2 : value <= 160 ? 3 : 4;
}
inline uint8_t nextVolume(uint8_t value) {
  static constexpr uint8_t levels[] = {0, 48, 96, 160, 224};
  return levels[(volumeNotches(value) + 1) % 5];
}
inline void line(M5Canvas& c, float x0, float y0, float x1, float y1, uint32_t color, float width = 2) {
  c.drawWedgeLine(x0, y0, x1, y1, width / 2, width / 2, color);
}
inline void arc(M5Canvas& c, float x, float y, float radius, float start, float end,
                uint32_t color, float width = 2) {
  constexpr float radians = 3.14159265f / 180.f;
  for (float a = start; a < end; a += 7.f) {
    const float b = std::min(end, a + 7.f);
    line(c, x + radius * cosf(a * radians), y + radius * sinf(a * radians),
         x + radius * cosf(b * radians), y + radius * sinf(b * radians), color, width);
  }
}
inline void wifi(M5Canvas& c, const State& s) {
  int bars = s.rssi >= -58 ? 3 : s.rssi >= -72 ? 2 : 1;
  for (int i = 1; i <= 3; ++i)
    arc(c, 178, 29, i * 5, 224, 316, s.wifi && i <= bars ? Ink : Muted, 2.4f);
  c.fillSmoothCircle(178, 29, 1.8f, s.wifi ? Ink : Muted);
  if (!s.wifi) line(c, 168, 13, 188, 31, Ink, 2.3f);
}
inline void battery(M5Canvas& c, const State& s) {
  const uint32_t color = s.battery >= 0 && s.battery <= 20 && !s.charging ? 0xCF5570U : Ink;
  c.fillSmoothRoundRect(202, 14, 27, 15, 4, color);
  c.fillSmoothRoundRect(204, 16, 23, 11, 2, Background);
  c.fillSmoothRoundRect(229, 18, 3, 7, 1, color);
  if (s.battery < 0) c.fillRoundRect(211, 20, 9, 2, 1, Muted);
  else {
    const int width = (19 * std::clamp(s.battery, 0, 100) + 99) / 100;
    if (width) c.fillRoundRect(206, 18, width, 7, 1, color);
  }
  if (s.charging) {
    c.fillTriangle(217, 12, 210, 22, 216, 22, 0xD28B19U);
    c.fillTriangle(214, 21, 220, 21, 213, 32, 0xD28B19U);
  }
}
inline void speaker(M5Canvas& c, int x, int y, int notches) {
  c.fillRoundRect(x, y + 8, 7, 9, 1, Ink);
  c.fillTriangle(x + 5, y + 8, x + 14, y + 3, x + 14, y + 22, Ink);
  c.fillTriangle(x + 5, y + 17, x + 14, y + 3, x + 14, y + 22, Ink);
  for (int i = 0; i < 4; ++i) {
    int height = 5 + i * 4;
    c.fillSmoothRoundRect(x + 20 + i * 6, y + 13 - height / 2, 3, height, 1.5f,
                          i < notches ? Ink : Muted);
  }
  if (!notches) line(c, x - 1, y + 2, x + 16, y + 23, 0xCF5570U, 2);
}
inline void buttons(M5Canvas& c, uint8_t volume) {
  c.fillSmoothRoundRect(12, 202, 127, 29, 14, Outline);
  c.fillSmoothRoundRect(14, 204, 123, 25, 12, Surface);
  arc(c, 30, 217, 7, -100, 155, Ink, 2);
  c.fillTriangle(21, 212, 21, 219, 27, 216, Ink);
  text(c, ui_fonts::Sans16, "New chat", 88, 216, Ink, Surface);
  c.fillSmoothRoundRect(153, 202, 75, 29, 14, Outline);
  c.fillSmoothRoundRect(155, 204, 71, 25, 12, Surface);
  speaker(c, 167, 204, volumeNotches(volume));
}
inline void hint(M5Canvas& c, const char* value) {
  String remaining(value), first;
  while (remaining.length()) {
    int space = remaining.indexOf(' ');
    String word = space < 0 ? remaining : remaining.substring(0, space);
    String candidate = first.length() ? first + " " + word : word;
    if (textWidth(ui_fonts::Sans14, candidate.c_str()) > 216 && first.length()) break;
    first = candidate;
    remaining = space < 0 ? String() : remaining.substring(space + 1);
  }
  while (textWidth(ui_fonts::Sans14, first.c_str()) > 216 && first.length()) first.remove(first.length() - 1);
  if (!remaining.length()) { text(c, ui_fonts::Sans14, first.c_str(), 120, 186, Ink, Background); return; }
  while (textWidth(ui_fonts::Sans14, remaining.c_str()) > 210 && remaining.length()) remaining.remove(remaining.length() - 1);
  text(c, ui_fonts::Sans14, first.c_str(), 120, 174, Ink, Background);
  text(c, ui_fonts::Sans14, remaining.c_str(), 120, 190, Ink, Background);
}
inline void draw(M5Canvas& c, const State& s) {
  c.fillScreen(Background);
  if (s.mode == Mode::WifiSetup) {
    constexpr uint32_t White = 0xffffffU;
    c.fillScreen(White);
    text(c, ui_fonts::Sans16, "1. Scan QR code", 120, 20, Ink, White);
    // Four pixels/module, with more than the required four-module white
    // quiet zone and comfortable space for the numbered instructions.
    c.qrcode(s.setupQr,62,51,116,3,false);
    char visit[48]; snprintf(visit,sizeof(visit),"2. Visit %s",captain_portal::Name);
    text(c,ui_fonts::Sans16,visit,120,200,Ink,White);
    text(c, ui_fonts::Sans14, "(OK to exit)", 120, 225, Ink, White);
    return;
  }
  wifi(c, s); battery(c, s);
  uint32_t fill = 0xD4C9FFU, accent = 0x69629CU;
  if (s.mode == Mode::Listening) { fill = 0xC5F1DDU; accent = 0x3E8C78U; }
  if (s.mode == Mode::Speaking) { fill = 0xC8DDFFU; accent = 0x5276ACU; }
  if (s.mode == Mode::Error) { fill = 0xFFE0E7U; accent = 0xB15272U; }
  const bool active = s.mode == Mode::Listening || s.mode == Mode::Speaking;
  const bool longDetail = textWidth(ui_fonts::Sans14, s.detail) > 216 &&
      (s.mode == Mode::Connecting || s.mode == Mode::Error);
  const float centerY = longDetail ? 84.f : 91.f;
  const float radius = (longDetail ? 40.f : 46.f) + (active ? s.amplitude * 4.f : sinf(s.seconds * 1.7f)) + s.pulse * 3.f;
  c.fillSmoothCircle(120, centerY + 4, radius + 4, 0xE2DCF4U);
  c.fillSmoothCircle(120, centerY, radius + 2.5f, accent);
  c.fillSmoothCircle(120, centerY, radius, fill);
  if (s.mode == Mode::Connecting || s.mode == Mode::Thinking || s.mode == Mode::Reset || s.mode == Mode::Setup) {
    for (int i = 0; i < 3; ++i)
      c.fillSmoothCircle(102 + i * 18, centerY - 3 * sinf(s.seconds * 4.f - i * .8f), 4.5f, accent);
  } else if (s.mode == Mode::Error) {
    c.fillSmoothRoundRect(117, centerY - 19, 6, 24, 3, accent); c.fillSmoothCircle(120, centerY + 14, 3, accent);
  } else {
    for (int i = 0; i < 5; ++i) {
      const float weight = 1.f - abs(i - 2) * .22f;
      const int height = active ? int(10 + weight * (14 + s.amplitude * 18) *
                           (.65f + .35f * sinf(s.seconds * 6.f + i * .85f))) : 12 + (2 - abs(i - 2)) * 8;
      c.fillSmoothRoundRect(93 + i * 12, centerY - height / 2, 6, height, 3, accent);
    }
  }
  const char* title = "Hold OK to talk";
  const char* detail = "";
  switch (s.mode) {
    case Mode::Listening: title = "Listening"; detail = "Release to send"; break;
    case Mode::Thinking: title = "Thinking"; break;
    case Mode::Speaking: title = "Speaking"; detail = "Hold OK to interrupt"; break;
    case Mode::Connecting: title = "Connecting"; detail = s.detail; break;
    case Mode::Setup: title = "Let's connect"; detail = s.detail; break;
    case Mode::Error: title = "Try again"; detail = s.detail; break;
    case Mode::Reset: title = "New chat"; break;
    default: break;
  }
  text(c, ui_fonts::Sans24, title, 120, detail[0] ? (longDetail ? 148 : 156) : 171, Ink, Background);
  if (detail[0]) hint(c, detail);
  buttons(c, s.volume);
}
} // namespace voice_ui
