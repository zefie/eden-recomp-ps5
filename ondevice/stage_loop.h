// Music for the first start, from the player's own disc: the versions of stage 0's song, in the game's order.
#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace rex::filesystem {
class IFileSystem;
}

namespace eden {

/** 48 kHz stereo at 130 beats per minute. Each is 64 or 128 beats long and starts on the first beat. */
using StageLoops = std::array<std::vector<int16_t>, 6>;

constexpr size_t kBarFrames = 88616;             // 4 beats
constexpr size_t kPhraseFrames = kBarFrames * 32;  // 128 beats

/** False when the disc does not hold them as expected. */
bool ReadStageLoops(rex::filesystem::IFileSystem& files, StageLoops& loops);

/** Plays one version over and over. At the next bar another one fades in for a bar, from the same place in the song. */
class LoopPlayer {
 public:
  explicit LoopPlayer(StageLoops loops) : loops_(std::move(loops)) {}
  /** The loop to go to at the next bar. */
  void SetLoop(size_t loop) { next_ = loop < loops_.size() ? loop : loops_.size() - 1; }
  void ToggleMute() { mute_ = !mute_; }
  void FadeOut() { stop_ = true; }
  /** Writes stereo frames. False once it has faded out. */
  bool Fill(int16_t* out, size_t frames);

 private:
  StageLoops loops_;
  std::atomic<size_t> next_{0};
  std::atomic<bool> mute_{false}, stop_{false};
  size_t loop_ = 0, before_ = 0, at_ = 0;
  float volume_ = 0, sound_ = 1, blend_ = 1;
};

}  // namespace eden
