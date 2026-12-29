// Tries the parts of the console's first start on the PC.
//   loader_test disc FOLDER            what LookForDisc says
//   loader_test screens OUT            each screen as a .ppm
//   loader_test music IMAGE OUT.raw    the loader's music, all versions for 8 seconds each
//   loader_test generate IMAGE OUT     the sources that would be compiled
//   loader_test link FOLDER [LIBUNWIND]  links objects of the console's compiler, lists what is missing, and looks
//                                        places in the code up with LLVM's unwinder, which the console has
#include <dlfcn.h>
#include <sys/mman.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>

#include <rex/kernel/title_runtime.h>

#include "codegen/tool_runtime.h"
#include "disc_image.h"
#include "gamecode_build.h"
#include "progress_screen.h"

__asm__(".section .rodata\n.globl eden_manifest, eden_manifest_end\neden_manifest: .incbin \"" EDEN_MANIFEST "\"\neden_manifest_end: .byte 0\n"
        ".globl eden_prelude, eden_prelude_end, eden_arguments, eden_arguments_end\neden_prelude: eden_prelude_end: eden_arguments: eden_arguments_end: .byte 0\n.previous\n");
namespace eden {
std::string CompileGame(const GameSource&, std::vector<char>&) { return "not here"; }
void SetMusicLoop(size_t) {}
}  // namespace eden

int main(int argc, char** argv) {
  const std::string what = argc > 2 ? argv[1] : "";
  if (what == "disc") {
    const eden::DiscImage d = eden::LookForDisc(argv[2]);
    std::printf("state %d, %s, %llu of %llu, id %s\n", static_cast<int>(d.state), d.path.c_str(), (unsigned long long)d.size, (unsigned long long)d.whole, d.id.c_str());
  } else if (what == "screens") {
    std::vector<uint8_t> tiled(0x1000000), rgb(size_t{eden::kScreenWidth} * eden::kScreenHeight * 3);
    for (int i = 0; i < 5; ++i) {
      eden::DrawProgressBase(tiled.data(), static_cast<eden::Screen>(i));
      eden::DrawProgress(tiled.data(), i == 0 ? .57 : i == 2 ? .21 : -1, 3.3);
      for (unsigned y = 0; y < eden::kScreenHeight; ++y)
        for (unsigned x = 0; x < eden::kScreenWidth; ++x) std::memcpy(&rgb[(size_t{y} * eden::kScreenWidth + x) * 3], &tiled[eden::DisplayOffset(x, y)], 3);
      std::ofstream out(std::string(argv[2]) + "/screen" + std::to_string(i) + ".ppm", std::ios::binary);
      out << "P6 1920 1080 255\n";
      out.write(reinterpret_cast<char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
    }
  } else if (what == "music" && argc > 3) {
    rex::codegen::ToolApp tools("eden-test", "/tmp");
    auto title = tools.Open(argv[2]);
    eden::StageLoops loops;
    const auto start = std::chrono::steady_clock::now();
    if (!title || !eden::ReadStageLoops(title->GetRuntime().GetFileSystem(), loops)) return std::puts("no music"), 1;
    std::printf("decoded in %.1f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    eden::LoopPlayer player(std::move(loops));
    std::ofstream out(argv[3], std::ios::binary);
    std::vector<int16_t> pcm(4800 * 2);
    for (int i = 0; i < 6 * 80; ++i) {
      player.SetLoop(static_cast<size_t>(i / 80));
      player.Fill(pcm.data(), 4800);
      out.write(reinterpret_cast<char*>(pcm.data()), static_cast<std::streamsize>(pcm.size() * 2));
    }
  } else if (what == "generate" && argc > 3) {
    std::vector<eden::GameSource> sources;
    const std::string out = argv[3];
    const std::string why = eden::GenerateGame(argv[2], out + "/work", 12, sources, {});
    if (!why.empty()) return std::puts(why.c_str()), 1;
    for (const auto& s : sources) std::ofstream(out + "/" + s.name + ".cpp", std::ios::binary) << "#include \"/game/prelude.h\"\n" << s.text;
    std::printf("%zu sources\n", sources.size());
  } else if (what == "link") {
    std::vector<eden::GameObject> objects;
    std::vector<std::filesystem::path> paths;
    if (std::ifstream list(std::string(argv[2]) + "/complete"); list) {  // the console's order
      for (std::string name, size; list >> name >> size;) paths.push_back(std::string(argv[2]) + "/" + name + ".o");
    } else {
      for (const auto& e : std::filesystem::directory_iterator(argv[2])) {
        if (e.path().extension() == ".o") paths.push_back(e.path());
      }
    }
    for (const auto& path : paths) {
      std::ifstream in(path, std::ios::binary);
      objects.push_back({path.stem().string(), {std::istreambuf_iterator<char>(in), {}}});
    }
    static eden::GameImage image;
    const std::string why = eden::LinkGame(objects, [](size_t size) {
      void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
      return p == MAP_FAILED ? nullptr : static_cast<uint8_t*>(p);
    }, image);
    std::printf("%zu objects, %zu MB: %s\n", objects.size(), image.size >> 20, why.empty() ? "linked" : why.c_str());
    if (!why.empty()) return 1;
    if (argc > 5 && std::string(argv[3]) == "where") {
      // loader_test link GAMECODE_FOLDER where LIBUNWIND OFFSET...: the guest function at an offset in the console's image
      void* const lib = dlopen(argv[4], RTLD_NOW | RTLD_LOCAL);
      if (!lib) return std::puts(dlerror()), 1;
      reinterpret_cast<void (*)(uintptr_t)>(dlsym(lib, "__unw_add_dynamic_eh_frame_section"))(reinterpret_cast<uintptr_t>(image.unwind));
      const auto find = reinterpret_cast<const void* (*)(const void*, uintptr_t*)>(dlsym(lib, "_Unwind_Find_FDE"));
      for (int i = 5; i < argc; ++i) {
        const size_t offset = std::strtoull(argv[i], nullptr, 16);
        uintptr_t bases[3] = {};
        find(image.base + offset, bases);
        std::printf("%zx: function at %zx, guest", offset, static_cast<size_t>(bases[2] - reinterpret_cast<uintptr_t>(image.base)));
        for (size_t at = 8; at + 8 <= image.size; at += 8) {
          uint64_t v, g;
          std::memcpy(&v, image.base + at, 8);
          std::memcpy(&g, image.base + at - 8, 8);
          if (v == bases[2] && g >= 0x82000000 && g < 0x84000000) std::printf(" %08zX", static_cast<size_t>(g));
        }
        std::puts("");
      }
      return 0;
    }
    if (argc > 3) {
      void* const lib = dlopen(argv[3], RTLD_NOW | RTLD_LOCAL);
      if (!lib) return std::puts(dlerror()), 1;
      const auto add_one = reinterpret_cast<void (*)(const void*)>(dlsym(lib, "__register_frame"));
      const auto add = reinterpret_cast<void (*)(uintptr_t)>(dlsym(lib, "__unw_add_dynamic_eh_frame_section"));
      const auto find = reinterpret_cast<const void* (*)(const void*, uintptr_t*)>(dlsym(lib, "_Unwind_Find_FDE"));
      const auto count = [&] {
        size_t found = 0;
        for (size_t i = 0; i < 64; ++i) {
          uintptr_t bases[3] = {};
          found += find(image.base + image.code_size / 64 * i + 1, bases) != nullptr;
        }
        return found;
      };
      add_one(image.unwind);
      std::printf("__register_frame: %zu of 64 places found\n", count());
      const auto start = std::chrono::steady_clock::now();
      add(reinterpret_cast<uintptr_t>(image.unwind));
      std::printf("whole table: %zu of 64 places found, %.2f s\n", count(), std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    }
    return 0;
  }
}
