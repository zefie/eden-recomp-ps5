#include "progress_music.h"

#include <pthread.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>

extern "C" {
int sceAudioOutInit(void);
int sceAudioOutOpen(int user, int type, int index, unsigned frames, unsigned rate, unsigned format);
int sceAudioOutOutput(int port, const void* pcm);
int sceAudioOutClose(int port);
int sceUserServiceInitialize(const void* params);
int sceUserServiceGetInitialUser(int* user);
int scePadInit(void);
int scePadOpen(int user, int type, int index, const void* params);
int scePadClose(int handle);
int scePadRead(int handle, void* records, int capacity);
}

namespace eden {

namespace {

constexpr size_t kGrain = 1024;  // long enough to stay fed while every core compiles
constexpr uint32_t kSquare = 1u << 15, kIntercepted = 1u << 31;
constexpr int kRecords = 16;
constexpr size_t kRecordSize = 120;

std::unique_ptr<LoopPlayer> g_player;
std::atomic<size_t> g_loop{0};
int g_port = -1, g_pad = -1;
pthread_t g_thread;

/** Whether Square went down since the last call. */
bool SquarePressed() {
  alignas(16) static unsigned char records[kRecords * kRecordSize];
  static bool down = true;  // one that is held from before does not count
  bool pressed = false;
  const int count = g_pad >= 0 ? scePadRead(g_pad, records, kRecords) : 0;
  for (int i = 0; i < std::min(count, kRecords); ++i) {
    uint32_t buttons;
    std::memcpy(&buttons, records + static_cast<size_t>(i) * kRecordSize, 4);
    const bool now = !(buttons & kIntercepted) && (buttons & kSquare);
    pressed |= now && !down;
    down = now;
  }
  return pressed;
}

void* Play(void*) {
  alignas(64) int16_t pcm[kGrain * 2];
  for (bool more = true; more;) {
    g_player->SetLoop(g_loop);
    more = g_player->Fill(pcm, kGrain);
    if (sceAudioOutOutput(g_port, pcm) < 0) break;
    if (SquarePressed()) g_player->ToggleMute();
  }
  return nullptr;
}

}  // namespace

void PlayMusic(StageLoops loops) {
  if (g_port >= 0) return;
  g_player = std::make_unique<LoopPlayer>(std::move(loops));
  sceAudioOutInit();  // fails when it is already done, as do the next two
  g_port = sceAudioOutOpen(0xFF, 0, 0, kGrain, 48000, 1);
  int user = -1;
  sceUserServiceInitialize(nullptr);
  scePadInit();
  if (sceUserServiceGetInitialUser(&user) >= 0) g_pad = scePadOpen(user, 0, 0, nullptr);
  if (g_port >= 0 && pthread_create(&g_thread, nullptr, Play, nullptr) == 0) return;
  std::fprintf(stderr, "first start music: 0x%08X\n", static_cast<unsigned>(g_port));
  if (g_port >= 0) sceAudioOutClose(g_port);
  if (g_pad >= 0) scePadClose(g_pad);
  g_port = g_pad = -1;
}

void SetMusicLoop(size_t loop) {
  g_loop = loop;  // the thread that plays takes it from there
}

void StopMusic() {
  if (g_port < 0) return;
  g_player->FadeOut();
  pthread_join(g_thread, nullptr);
  sceAudioOutOutput(g_port, nullptr);  // waits for the last of it
  sceAudioOutClose(g_port);
  if (g_pad >= 0) scePadClose(g_pad);
  g_port = g_pad = -1;
  g_player.reset();
}

}  // namespace eden
