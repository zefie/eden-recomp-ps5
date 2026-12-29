#include "progress_screen.h"

#include <algorithm>
#include <cmath>
#include <cstring>

__asm__(".section .rodata\n.hidden eden_progress_text\n.hidden eden_progress_text_end\n.globl eden_progress_text\n.globl eden_progress_text_end\n"
        "eden_progress_text:\n.incbin \"" EDEN_PROGRESS_TEXT "\"\neden_progress_text_end:\n.previous\n");
extern "C" const unsigned char eden_progress_text[], eden_progress_text_end[];
__asm__(".section .rodata\n.hidden eden_progress_picture\n.hidden eden_progress_picture_end\n.globl eden_progress_picture\n.globl eden_progress_picture_end\n"
        "eden_progress_picture:\n.incbin \"" EDEN_PROGRESS_PICTURE "\"\neden_progress_picture_end:\n.previous\n");
extern "C" const unsigned char eden_progress_picture[], eden_progress_picture_end[];

namespace eden {

namespace {

uint32_t Load(const unsigned char* p) { return uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | p[3]; }

void Put(uint8_t* pixels, unsigned x, unsigned y, unsigned r, unsigned g, unsigned b) {
  if (x >= kScreenWidth || y >= kScreenHeight) return;
  const uint32_t color = r | g << 8 | b << 16 | 0xFF000000u;
  std::memcpy(pixels + DisplayOffset(x, y), &color, 4);
}

struct Text {
  const unsigned char* coverage = nullptr;
  unsigned width = 0, height = 0;
};
Text FindText(const char* name) {
  for (const unsigned char* p = eden_progress_text; p + 24 <= eden_progress_text_end;) {
    const Text text{p + 24, Load(p + 16), Load(p + 20)};
    if (std::strncmp(reinterpret_cast<const char*>(p), name, 16) == 0) return text;
    p += 24 + size_t{text.width} * text.height;
  }
  return {};
}

void DrawText(uint8_t* pixels, const Text& text, unsigned from, unsigned width, unsigned x, unsigned y, unsigned level) {
  for (unsigned v = 0; v < text.height; ++v) {
    for (unsigned u = 0; u < width; ++u) {
      const unsigned c = text.coverage[v * text.width + from + u] * level / 255;
      Put(pixels, x + u, y + v, c, c, c);
    }
  }
}

constexpr Rect kBar{460, 850, 1000, 22};
constexpr unsigned kDigitsY = 892, kDigitWidth = 34;

}  // namespace

void DrawProgressBase(uint8_t* pixels, Screen screen) {
  for (unsigned y = 0; y < kScreenHeight; ++y) {
    for (unsigned x = 0; x < kScreenWidth; ++x) Put(pixels, x, y, 0, 0, 0);
  }
  // The picture: 448x448, red, green and blue
  constexpr unsigned kSide = 448;
  if (eden_progress_picture_end - eden_progress_picture >= static_cast<ptrdiff_t>(kSide * kSide * 3)) {
    for (unsigned y = 0; y < kSide; ++y) {
      for (unsigned x = 0; x < kSide; ++x) {
        const unsigned char* const rgb = eden_progress_picture + (y * kSide + x) * 3;
        Put(pixels, (kScreenWidth - kSide) / 2 + x, 170 + y, rgb[0], rgb[1], rgb[2]);
      }
    }
  }
  constexpr const char* kNames[5][3] = {{"make0", "make1", "make2"}, {"wait0", "wait1", "wait2"}, {"copy0", "copy1", "copy2"}, {"wrong0", "wrong1", "wrong2"}, {"start0", "start1", "start2"}};
  constexpr unsigned kLines[3] = {670, 742, 786};
  for (unsigned i = 0; i < 3; ++i) {
    const Text text = FindText(kNames[static_cast<int>(screen)][i]);
    if (text.width) DrawText(pixels, text, 0, text.width, (kScreenWidth - text.width) / 2, kLines[i], i ? 170 : 255);
  }
}

Rect DrawProgress(uint8_t* pixels, double part, double seconds) {
  const bool wander = part < 0;
  part = std::clamp(part, 0.0, 1.0);
  const double spot = (0.5 - 0.5 * std::cos(seconds * 1.6)) * (kBar.width - 8);
  const double end = part * (kBar.width - 8);
  const double light = std::fmod(seconds / 2.5, 1.0) * (end + 240) - 120;  // runs along the bar, to show that it lives
  for (unsigned x = 0; x < kBar.width; ++x) {
    const double at = static_cast<double>(x) - 4;
    const double cover = wander ? std::exp(-std::pow((at - spot) / 90, 2)) : std::clamp(end - at, 0.0, 1.0);
    const double shine = wander ? 0 : std::exp(-std::pow((at - light) / 50, 2)) * 1.0;
    const auto white = static_cast<unsigned>((200 + 55 * shine) * cover + 16 * (1 - cover));
    for (unsigned y = 0; y < kBar.height; ++y) {
      const bool frame = x < 2 || y < 2 || x >= kBar.width - 2 || y >= kBar.height - 2;
      const bool gap = !frame && (x < 4 || y < 4 || x >= kBar.width - 4 || y >= kBar.height - 4);
      if (frame) Put(pixels, kBar.x + x, kBar.y + y, 150, 150, 160);
      else if (gap) Put(pixels, kBar.x + x, kBar.y + y, 0, 0, 0);
      else Put(pixels, kBar.x + x, kBar.y + y, white, white, white);
    }
  }
  const Text digits = FindText("digits");
  const auto percent = static_cast<unsigned>(part * 100);
  const unsigned glyphs[4] = {percent / 100, percent / 10 % 10, percent % 10, 10};
  const unsigned skip = percent >= 100 ? 0 : percent >= 10 ? 1 : 2, count = 4 - skip;
  const unsigned area = 4 * kDigitWidth, left = (kScreenWidth - area) / 2;
  for (unsigned y = 0; y < digits.height; ++y) {
    for (unsigned x = 0; x < area; ++x) Put(pixels, left + x, kDigitsY + y, 0, 0, 0);
  }
  for (unsigned i = 0; i < count && !wander; ++i) {
    DrawText(pixels, digits, glyphs[skip + i] * kDigitWidth, kDigitWidth, (kScreenWidth - count * kDigitWidth) / 2 + i * kDigitWidth, kDigitsY, 255);
  }
  return {kBar.x, kBar.y, kBar.width, kDigitsY + digits.height - kBar.y};
}

}  // namespace eden
