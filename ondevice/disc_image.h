// Finds the player's disc image and tells whether all of it is there yet. Reads small pieces only.
#pragma once
#include <cstdint>
#include <string>

namespace eden {

struct DiscImage {
  enum class State { kNone, kArriving, kWrong, kReady };
  State state = State::kNone;
  std::string path;
  uint64_t size = 0;
  uint64_t whole = 0;  // where the last file of the disc ends; 0 while that cannot be read yet
  std::string id;      // of the game's program on it, when ready
};

/** The best candidate in the folder: Child of Eden before other discs. */
DiscImage LookForDisc(const std::string& folder);

}  // namespace eden
