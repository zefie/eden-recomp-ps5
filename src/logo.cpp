// eden - zefie's logo, between those of Ubisoft and Q Entertainment. ps5/logo.bin is made by art/pack_logo.py.
// A thread unpacks each picture ahead of time, the sound is added to what the game plays.
#include "src/logo.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#include "rexglue-sdk/thirdparty/stb/stb_image.h"
#pragma clang diagnostic pop

__asm__(".section .rodata\n.balign 16\n.globl eden_logo\n.hidden eden_logo\neden_logo:\n.incbin \"" EDEN_LOGO "\"\n.previous\n");
extern "C" const unsigned char eden_logo[];

namespace rex::kernel {
extern std::atomic<void (*)(float* planar, size_t samples)> g_audio_mixin;  // src/kernel/apu.cpp
}

namespace {

uint32_t Word(size_t index) {
  uint32_t value;
  std::memcpy(&value, eden_logo + index * 4, 4);
  return value;
}

double Now() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

struct Picture {
  int index = -1, width = 0, height = 0;
  std::unique_ptr<unsigned char, void (*)(void*)> pixels{nullptr, stbi_image_free};
};

std::atomic<bool> g_started{false}, g_plays{false};
std::atomic<double> g_from{0};
std::atomic<size_t> g_sample{0};
std::mutex g_mutex;
Picture g_ready;  // the newest unpacked picture that was not drawn yet

int PictureNow() { return static_cast<int>((Now() - g_from) * Word(1)); }

void Unpack() {
  const int count = static_cast<int>(Word(0));
  std::vector<size_t> at(static_cast<size_t>(count) + 1, (3 + static_cast<size_t>(count)) * 4);
  for (int i = 0; i < count; ++i) at[i + 1] = at[i] + Word(3 + static_cast<size_t>(i));
  for (int i = 0; g_plays;) {
    Picture picture;
    int channels = 0;
    picture.index = i;
    picture.pixels.reset(stbi_load_from_memory(eden_logo + at[i], static_cast<int>(at[i + 1] - at[i]), &picture.width, &picture.height, &channels, 4));
    while (g_plays && PictureNow() < i) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    if (picture.pixels) {
      std::lock_guard lock(g_mutex);
      g_ready = std::move(picture);
    }
    i = std::max(i + 1, PictureNow());  // leaves pictures out when it is late
    if (i >= count) break;
  }
  while (g_plays && PictureNow() < count) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  LogoStop();
}

void AddSound(float* planar, size_t samples) {
  if (!g_plays) return;
  const size_t total = Word(2) / 4, from = g_sample.fetch_add(samples);
  size_t start = (3 + static_cast<size_t>(Word(0))) * 4;
  for (uint32_t i = 0; i < Word(0); ++i) start += Word(3 + i);
  for (size_t n = 0; n < samples && from + n < total; ++n) {
    int16_t pair[2];
    std::memcpy(pair, eden_logo + start + (from + n) * 4, 4);
    planar[n] += static_cast<float>(pair[0]) / 32768.0f;
    planar[samples + n] += static_cast<float>(pair[1]) / 32768.0f;
  }
}

}  // namespace

void LogoStart() {
  if (g_started.exchange(true)) return;
  g_from = Now();
  g_plays = true;
  rex::kernel::g_audio_mixin = AddSound;
  std::thread(Unpack).detach();
  std::fprintf(stderr, "[eden] logo starts\n");
}

bool LogoPlays() { return g_plays; }

void LogoStop() {
  if (!g_plays.exchange(false)) return;
  rex::kernel::g_audio_mixin = nullptr;
  std::fprintf(stderr, "[eden] logo ends after %.2f s\n", Now() - g_from);
}

void LogoDraw() {
  static std::unique_ptr<ImTextureData> texture;
  if (!g_plays) {
    if (!texture) return;
    if (texture->Status == ImTextureStatus_Destroyed) {
      ImGui::UnregisterUserTexture(texture.get());
      texture.reset();
    } else {
      texture->SetStatus(ImTextureStatus_WantDestroy);
    }
    return;
  }
  Picture picture;
  {
    std::lock_guard lock(g_mutex);
    std::swap(picture, g_ready);
  }
  if (picture.pixels) {
    if (!texture) {
      texture = std::make_unique<ImTextureData>();
      texture->Create(ImTextureFormat_RGBA32, picture.width, picture.height);
      texture->UseColors = true;
      ImGui::RegisterUserTexture(texture.get());
    } else if (texture->Status == ImTextureStatus_OK) {
      texture->SetStatus(ImTextureStatus_WantUpdates);
    }
    std::memcpy(texture->GetPixels(), picture.pixels.get(), static_cast<size_t>(picture.width) * picture.height * 4);
  }
  const ImVec2 size = ImGui::GetIO().DisplaySize;
  ImDrawList* list = ImGui::GetBackgroundDrawList();
  list->AddRectFilled(ImVec2(0, 0), size, IM_COL32_BLACK);
  if (!texture) return;
  const float scale = std::min(size.x / texture->Width, size.y / texture->Height);
  const ImVec2 half(texture->Width * scale / 2, texture->Height * scale / 2), middle(size.x / 2, size.y / 2);
  list->AddImage(texture->GetTexRef(), ImVec2(middle.x - half.x, middle.y - half.y), ImVec2(middle.x + half.x, middle.y + half.y));
}
