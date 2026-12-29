// The screens of the first start: waiting for the package, its copying, and the making of the game's code. Drawn by the CPU straight to the display: the
// engine and its graphics driver start later, and need the display to themselves.
#pragma once
#include <cstddef>
#include <cstdint>

namespace eden {

constexpr unsigned kScreenWidth = 1920, kScreenHeight = 1080;

/** Where a pixel is in the display's memory, in 64 KB tiles of 128x128 pixels. */
constexpr size_t DisplayOffset(unsigned x, unsigned y) {
  const uint32_t in = ((y << 4) & 0x70u) ^ ((y << 5) & 0xF00u) ^ ((y << 9) & 0x1000u) ^ ((y << 8) & 0x4000u) ^
                      ((x << 2) & 0xCu) ^ ((x << 5) & 0x380u) ^ ((x << 4) & 0x400u) ^ ((x << 6) & 0x800u) ^ ((x << 9) & 0xA000u);
  return (static_cast<size_t>((y >> 7) * ((kScreenWidth + 127) >> 7) + (x >> 7)) << 16) + in;
}

struct Rect {
  unsigned x, y, width, height;
};
enum class Screen { kMake, kWait, kCopy, kWrong, kStart };
/** Draws the parts that stay: the picture and the texts. */
void DrawProgressBase(uint8_t* pixels, Screen screen);
/** Draws the bar and the number, or a light that wanders when part is below 0. Returns what it changed. */
Rect DrawProgress(uint8_t* pixels, double part, double seconds);

/** Opens the display and draws in a thread of its own. False when the display cannot be used. */
bool OpenProgress();
void SetScreen(Screen screen);
/** For kMake, total is 0 while the disc is being read. For kCopy these are bytes. */
void SetProgress(size_t done, size_t total);
/** Gives the display back. */
void CloseProgress();

}  // namespace eden
