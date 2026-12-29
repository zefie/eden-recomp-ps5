// Makes the game's code on the console from the player's own package: ReXGlue turns it into C++, Clang compiles that.
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "gamecode_link.h"
#include "stage_loop.h"

namespace eden {

/** done of total files; total is 0 while the package is being read. Called from one thread at a time. */
using GameProgress = std::function<void(size_t done, size_t total)>;
/** Gets the music for the wait, once and early. Not called when the package has none. */
using GameMusic = std::function<void(StageLoops loops)>;

/** What the objects depend on: the program on the disc (DiscImage::id) and this build of the app. Names their folder. */
std::string GameCodeId(const std::string& program);

/** Reads the finished objects of this id. False when there are none, or not all. */
bool LoadGameCode(const std::filesystem::path& folder, const std::string& id, std::vector<GameObject>& objects);

/**
 * Makes the objects and keeps them. Those of an attempt that was cut short are used again.
 * Returns what went wrong, or nothing.
 */
std::string BuildGameCode(const std::filesystem::path& package, const std::filesystem::path& folder,
                          const std::string& id, unsigned threads, const GameProgress& progress, const GameMusic& music = {});

struct GameSource {
  std::string name;
  std::string text;
};
/** gamecode_generate.cpp: runs ReXGlue. The sources are whole files that need only the prelude. */
std::string GenerateGame(const std::filesystem::path& package, const std::filesystem::path& work, unsigned threads,
                         std::vector<GameSource>& sources, const GameMusic& music);
/** gamecode_compile.cpp: runs Clang on one source. Several threads may call it. */
std::string CompileGame(const GameSource& source, std::vector<char>& object);

}  // namespace eden
