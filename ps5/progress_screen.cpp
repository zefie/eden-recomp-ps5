#include "progress_screen.h"
#include "progress_music.h"

#include <pthread.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <chrono>

#include <ps5platform/videoout.h>

extern "C" {
size_t sceKernelGetDirectMemorySize(void);
int sceKernelAllocateDirectMemory(int64_t, int64_t, size_t, size_t, int, int64_t*);
int sceKernelMapDirectMemory(void**, size_t, int, int, int64_t, size_t);
int sceKernelReleaseDirectMemory(int64_t, size_t);
int sceKernelMunmap(void*, size_t);
}

namespace eden {

namespace {

constexpr size_t kFrame = 0x1000000, kAlign = 0x200000;
constexpr uint64_t kRgba8 = UINT64_C(0x8000000022000000);

int g_video = -1;
int64_t g_physical = 0;
uint8_t* g_memory = nullptr;
pthread_t g_thread;
std::atomic<bool> g_stop{false};
std::atomic<size_t> g_done{0}, g_total{0};
std::atomic<Screen> g_screen{Screen::kMake};
Screen g_drawn[2];  // whose texts each picture has

// A cache line holds 4x4 pixels.
void Flush(const uint8_t* pixels, const Rect& r) {
  for (unsigned y = r.y & ~3u; y < r.y + r.height; y += 4) {
    for (unsigned x = r.x & ~3u; x < r.x + r.width; x += 4) __builtin_ia32_clflush(pixels + DisplayOffset(x, y));
  }
  __builtin_ia32_mfence();
}

void* Draw(void*) {
  const auto start = std::chrono::steady_clock::now();
  double shown = 0, last = 0, since = 0;
  Screen screen = g_drawn[0];
  for (unsigned frame = 1; !g_stop; ++frame) {
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    // Reading takes about a tenth of the time and has no steps of its own. Each file then takes a while, so the bar
    // creeps towards the next step and never past it.
    if (screen != g_screen) {
      screen = g_screen;
      shown = 0;
      since = now;
    }
    const size_t done = g_done, total = g_total;
    const double at = total ? 0.1 + 0.9 * static_cast<double>(done) / static_cast<double>(total) : 0.1 * (1 - std::exp((since - now) / 8));
    const double next = total ? std::min(1.0, at + 0.9 * 8 / static_cast<double>(total)) : at;
    const double step = now - last;
    last = now;
    shown = shown < at ? std::min(at, shown + std::max(0.02, at - shown) * 2 * step) : shown + std::max(0.0, next - shown) * 0.05 * step;
    uint8_t* const pixels = g_memory + (frame & 1) * kFrame;
    if (g_drawn[frame & 1] != screen) {
      g_drawn[frame & 1] = screen;
      DrawProgressBase(pixels, screen);
      Flush(pixels, {0, 0, kScreenWidth, kScreenHeight});
    }
    double part = shown;
    // The music goes by what the bar shows: its six versions share it evenly.
    if (screen == Screen::kMake) SetMusicLoop(static_cast<size_t>(shown * 6));
    if (screen == Screen::kCopy) part = total ? static_cast<double>(done) / static_cast<double>(total) : 0;
    if (screen == Screen::kWait || screen == Screen::kWrong || screen == Screen::kStart || (screen == Screen::kCopy && !total)) part = -1;
    Flush(pixels, DrawProgress(pixels, part, now));
    if (sceVideoOutSubmitFlip(g_video, static_cast<int>(frame & 1), PS5_VIDEO_OUT_FLIP_VSYNC, frame) < 0) break;
    usleep(50'000);  // the rest of the processor is for the compiler
  }
  return nullptr;
}

void Release() {
  if (g_video >= 0) {
    for (int i = 0; i < 60 && sceVideoOutIsFlipPending(g_video) > 0; ++i) usleep(16'000);
    for (int i = 0; i < 30 && sceVideoOutUnregisterBuffers(g_video, 0) == PS5_VIDEO_OUT_ERROR_BUSY; ++i) usleep(16'000);
    sceVideoOutClose(g_video);
  }
  g_video = -1;
  if (g_memory) sceKernelMunmap(g_memory, kFrame * 2);
  g_memory = nullptr;
  if (g_physical) sceKernelReleaseDirectMemory(g_physical, kFrame * 2);
  g_physical = 0;
}

}  // namespace

bool OpenProgress() {
  g_video = sceVideoOutOpen(PS5_VIDEO_OUT_USER_SYSTEM, 0, 0, nullptr);
  void* memory = nullptr;
  int result = g_video;
  if (result >= 0) {
    result = sceKernelAllocateDirectMemory(0, static_cast<int64_t>(sceKernelGetDirectMemorySize()), kFrame * 2, kAlign, 3, &g_physical);
  }
  if (result >= 0) result = sceKernelMapDirectMemory(&memory, kFrame * 2, 0x33, 0, g_physical, kAlign);
  if (result >= 0) {
    g_memory = static_cast<uint8_t*>(memory);
    ps5_video_out_buffer buffers[2] = {};
    for (int i = 0; i < 2; ++i) {
      uint8_t* const pixels = g_memory + static_cast<size_t>(i) * kFrame;
      g_drawn[i] = g_screen;
      DrawProgressBase(pixels, g_drawn[i]);
      DrawProgress(pixels, g_drawn[i] == Screen::kMake || g_drawn[i] == Screen::kCopy ? 0 : -1, 0);
      Flush(pixels, {0, 0, kScreenWidth, kScreenHeight});
      buffers[i].data = pixels;
    }
    alignas(16) uint8_t attribute[PS5_VIDEO_OUT_ATTRIBUTE_BYTES] = {};
    sceVideoOutSetFlipRate(g_video, 0);
    sceVideoOutSetBufferAttribute2(attribute, kRgba8, PS5_VIDEO_OUT_TILING_64KB_R_X, kScreenWidth, kScreenHeight, 0, 0, 0);
    result = sceVideoOutRegisterBuffers2(g_video, 0, 0, buffers, 2, attribute, 0, nullptr);
  }
  g_stop = false;
  if (result >= 0 && pthread_create(&g_thread, nullptr, Draw, nullptr) == 0) return true;
  std::fprintf(stderr, "progress screen: 0x%08X\n", static_cast<unsigned>(result));
  Release();
  return false;
}

void SetScreen(Screen screen) { g_screen = screen; }

void SetProgress(size_t done, size_t total) {
  g_done = done;
  g_total = total;
}

void CloseProgress() {
  if (g_video < 0) return;
  g_stop = true;
  pthread_join(g_thread, nullptr);
  Release();
}

}  // namespace eden
