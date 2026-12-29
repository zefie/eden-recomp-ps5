// Links game code that was compiled on the console into the running app.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace eden {

struct GameObject {
  std::string name;
  std::vector<char> data;  // an ELF64 x86-64 relocatable object
};

struct GameImage {
  uint8_t* base = nullptr;
  size_t size = 0;
  size_t code_size = 0;  // the part with code, at the start
  uint8_t* unwind = nullptr;  // .eh_frame of all objects, ended by a zero
};

/** Memory for the image: readable, writable and executable. */
using GameAllocate = std::function<uint8_t*(size_t size)>;

/** The app's functions and data that game code may use, sorted by name (gamecode_bridge.S). */
struct GameExport {
  const char* name;
  void* address;
};
/** Calls of the app into game code: each slot receives the address of the function with this name. */
struct GameImport {
  const char* name;
  void** slot;
};
extern "C" const GameExport eden_exports[], eden_exports_end[];
extern "C" const GameImport eden_imports[], eden_imports_end[];

/**
 * Links the objects and fills the slots. An app function takes the place of a weak game function with its name:
 * that is how the port changes the game. Returns what went wrong, or nothing.
 */
std::string LinkGame(std::span<const GameObject> objects, const GameAllocate& allocate, GameImage& image);

}  // namespace eden
