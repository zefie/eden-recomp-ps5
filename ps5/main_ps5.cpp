// PS5 title entry. The player's own disc image goes next to eboot.bin under any name. It is read in place.
//   PPSA58411/<image>               the .iso of the game disc
//   PPSA58411/userdata/logs         one log per start
//   PPSA58411/userdata/user         saves and shader caches
//   PPSA58411/userdata/gamecode     the game's code, made from the image on the first start
//   PPSA58411/userdata/start.txt    how the last start went, up to the game's first picture
//   PPSA58411/userdata/args.txt     optional, one extra setting per line:
//                                   scale=1, 2 or 3 draws at 720p, 1440p (the default) or 4K; rumble=0 to 100;
//                                   skip_intro=1 leaves out logos, prologue and opening movie;
//                                   online=0 turns the leaderboards off;
//                                   server=https://... is another leaderboard server;
//                                   tutorial=1 brings back the tutorials in the middle of play;
//                                   test_menu=1 has a test menu on L1 + R1 + Options
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <pthread.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <ps5platform/exec.h>
#include <ps5platform/klog.h>

#include "src/eden_hooks.h"
#include "disc_image.h"
#include "ui_files.h"
#include "gamecode_build.h"
#include "progress_music.h"
#include "progress_screen.h"

#include <rex/app/title_app.h>

#include "generated/default/eden_init.h"

// LLVM's unwinder. Its __register_frame takes a single entry, not a table as GCC's does.
extern "C" void __unw_add_dynamic_eh_frame_section(uintptr_t start);
struct dwarf_eh_bases {
  uintptr_t tbase, dbase, func;
};
extern "C" const void* _Unwind_Find_FDE(const void* pc, dwarf_eh_bases* bases);
int EdenFrames();  // eden_hooks.cpp: how many the game has shown
extern "C" int sceSystemServiceLoadExec(const char* path, const char* const* argv);
extern "C" int sceKernelSendNotificationRequest(int, void*, size_t, int);
extern "C" int sceSystemServiceHideSplashScreen(void);

// spdlog looks for this in the C library, which gives a title only the locked one.
extern "C" size_t fwrite_unlocked(const void* data, size_t size, size_t count, FILE* file) {
  return fwrite(data, size, count, file);
}

namespace {

constexpr const char* kTitle = "Child of Eden";

// /app0 takes no writes, so userdata is reached through the folder the title was installed from.
std::string MakeUserFolder() {
  for (const char* parent : {"/data/homebrew", "/mnt/usb0/homebrew", "/mnt/usb1/homebrew",
                             "/mnt/ext0/homebrew", "/mnt/ext1/homebrew"}) {
    const std::string folder = std::string(parent) + "/PPSA58411";
    if (access((folder + "/eboot.bin").c_str(), F_OK) != 0) continue;
    const std::string user = folder + "/userdata";
    mkdir(user.c_str(), 0777);
    const std::string probe = user + "/.write-test";
    if (FILE* file = std::fopen(probe.c_str(), "wb")) {
      std::fclose(file);
      unlink(probe.c_str());
      return user;
    }
    std::fprintf(stderr, "cannot write to %s\n", user.c_str());
  }
  return {};
}

[[noreturn]] void ExitTitle() {
  std::fflush(nullptr);
  usleep(300000);  // The klog thread writes its last lines.
  sceSystemServiceLoadExec("exit", nullptr);
  for (;;) sleep(1);
}

__attribute__((format(printf, 1, 2))) void Notify(const char* format, ...) {
  struct {
    char reserved[45];
    char message[3075];
  } request;
  std::memset(&request, 0, sizeof(request));
  va_list args;
  va_start(args, format);
  std::vsnprintf(request.message, sizeof(request.message), format, args);
  va_end(args);
  std::fprintf(stderr, "%s\n", request.message);
  sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
}

/** userdata/start.txt. Written line by line, so that a crash or a hang leaves the last step. */
std::string g_start_log;
__attribute__((format(printf, 1, 2))) void StartLog(const char* format, ...) {
  static timespec first = {};
  timespec now = {};
  clock_gettime(CLOCK_MONOTONIC, &now);
  if (!first.tv_sec) first = now;
  char text[1024];
  va_list args;
  va_start(args, format);
  std::vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  std::fprintf(stderr, "start: %s\n", text);
  if (FILE* file = std::fopen(g_start_log.c_str(), "ab")) {
    std::fprintf(file, "%4ld s  %s\n", static_cast<long>(now.tv_sec - first.tv_sec), text);
    std::fclose(file);
  }
}

/** Shows a screen. Without a display there are only notifications. */
void Show(eden::Screen screen) {
  static bool tried = false, open = false;
  eden::SetScreen(screen);
  if (!tried) open = eden::OpenProgress();
  if (!tried && !open) StartLog("the display cannot be used for the loader");
  tried = true;
}

/** Returns when a whole image of the game is there. Until then a screen says what to do, and shows the copying. */
eden::DiscImage WaitForDisc(const std::string& folder) {
  using State = eden::DiscImage::State;
  State before = State::kReady;
  for (;; usleep(1'000'000)) {
    const eden::DiscImage disc = eden::LookForDisc(folder);
    if (disc.state == State::kReady) return disc;
    if (disc.state != before) StartLog(disc.state == State::kArriving ? "waiting: the image is being copied" : disc.state == State::kWrong ? "waiting: another game's image" : "waiting: no image");
    before = disc.state;
    if (disc.state == State::kArriving) eden::SetProgress(disc.whole ? disc.size : 0, disc.whole);
    Show(disc.state == State::kArriving ? eden::Screen::kCopy : disc.state == State::kWrong ? eden::Screen::kWrong : eden::Screen::kWait);
  }
}

/** Makes the game's code from the image on the first start, and links it into the app. */
std::string PrepareGameCode(const eden::DiscImage& disc, const std::string& user) {
  const std::filesystem::path folder = user + "/gamecode";
  const std::string id = eden::GameCodeId(disc.id);
  std::vector<eden::GameObject> objects;
  if (!eden::LoadGameCode(folder, id, objects)) {
    StartLog("making the game's code, %s", id.c_str());
    eden::SetProgress(0, 0);
    Show(eden::Screen::kMake);
    const std::string why = eden::BuildGameCode(disc.path, folder, id, 12, [](size_t done, size_t total) {
      if (done % 16 == 0) StartLog("%zu of %zu", done, total);
      eden::SetProgress(done, total);
    }, [](eden::StageLoops loops) {
      StartLog("music");
      eden::PlayMusic(std::move(loops));
    });
    eden::StopMusic();  // fades out under the full bar
    if (!why.empty()) return why;
    if (!eden::LoadGameCode(folder, id, objects)) return "the finished code cannot be read back";
  }
  Show(eden::Screen::kStart);
  StartLog("linking %zu files", objects.size());
  static ps5_exec_region region;
  static eden::GameImage image;
  const std::string why = eden::LinkGame(objects, [](size_t size) -> uint8_t* {
    // Near the app: the code calls into it tens of thousands of times.
    const ps5_exec_request request = {size, 0, reinterpret_cast<uintptr_t>(&ExitTitle), PS5_EXEC_NEAR};
    const int result = ps5_exec_alloc(&request, &region);
    if (result != 0) StartLog("no memory for %zu MB of code: 0x%08X", size >> 20, static_cast<unsigned>(result));
    return result == 0 ? static_cast<uint8_t*>(region.write_view) : nullptr;
  }, image);
  if (!why.empty()) return why;
  // The engine ends a game thread with an exception, which goes through the game's code.
  __unw_add_dynamic_eh_frame_section(reinterpret_cast<uintptr_t>(image.unwind));
  size_t found = 0;
  constexpr size_t kProbes = 64;
  const size_t code = image.code_size;
  for (size_t i = 0; i < kProbes; ++i) {
    dwarf_eh_bases bases = {};
    found += _Unwind_Find_FDE(image.base + code / kProbes * i + 1, &bases) != nullptr;
  }
  StartLog("unwind tables: %zu of %zu places found", found, kProbes);
  if (found < kProbes / 2) return "the game's code cannot be unwound";
  StartLog("%zu MB of code at %p", image.size >> 20, static_cast<void*>(image.base));
  return {};
}

/** Says so when the game shows nothing, in place of a black screen without an end. */
void* Watch(void*) {
  for (int second = 1; second <= 120; ++second) {
    sleep(1);
    if (EdenFrames() > 0) {
      StartLog("first picture");
      return nullptr;
    }
    if (second % 10 == 0) StartLog("no picture from the game for %d s", second);
    if (second == 30) Notify("%s started but shows nothing yet. If this stays, close it: userdata/start.txt and userdata/logs tell how far it got.", kTitle);
  }
  return nullptr;
}

class EdenApp : public rex::app::TitleApp {
 public:
  EdenApp() : TitleApp("eden", GetRecompiledModule()) {}

  rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
    EdenAddTestMenu(GetUI());
    return TitleApp::OnTitleLaunch(title);
  }
};

int Entry(const rex::CLIArgList& args) {
  EdenApp app;
  if (app.Init(args) && app.LaunchTitle()) app.Run();
  return app.Shutdown();
}

}  // namespace

int main() {
  ps5_klog_capture_stderr("eden: ");
  sceSystemServiceHideSplashScreen();
  const std::string user = MakeUserFolder();
  if (user.empty()) {
    Notify("Cannot write to the PPSA58411 folder. Install it in a homebrew folder and start this again.");
    ExitTitle();
  }
  g_start_log = user + "/start.txt";
  unlink(g_start_log.c_str());
  StartLog("started");
  eden::DiscImage disc;
  std::string why;
  try {
    // The folder itself, since /app0 may not show a file that comes later
    disc = WaitForDisc(user.substr(0, user.rfind('/')));
    StartLog("image: %s, %llu bytes of %llu needed", disc.path.c_str(), static_cast<unsigned long long>(disc.size), static_cast<unsigned long long>(disc.whole));
    why = PrepareGameCode(disc, user);
  } catch (const std::exception& e) {
    why = e.what();
  }
  if (!why.empty()) {
    StartLog("%s", why.c_str());
    eden::CloseProgress();
    Notify("The game's code could not be made: %.200s", why.c_str());
    ExitTitle();
  }
  eden::CloseProgress();
  const std::string ui = user + "/ui";  // menus with this controller's buttons and without Kinect
  try {
    why = eden::MakeUiFiles(disc.path, ui);
  } catch (const std::exception& e) {
    why = e.what();
  }
  StartLog("menu files: %s", why.empty() ? "ok" : why.c_str());
  StartLog("starting the engine");
  setenv("EDEN_FPS", "1", 0);
  setenv("EDEN_SLOW_FRAMES", (user + "/slow-frames.txt").c_str(), 0);  // the log has new shaders at the same clock
  // The driver's own cache would go in /app0, which takes no writes.
  setenv("MESA_SHADER_CACHE_DISABLE", "true", 1);
  std::vector<std::string> arguments = {"eden", "--app.root=" + user, "--title.game_root=" + disc.path, "--log.level=debug",
                                        "--log.flush_level=debug",
                                        // Shaders declare exports of up to 16 MB and write little of that. Copied back from an
                                        // older frame, the rest wiped newer data: sounds, and with them the game.
                                        "--gpu.xenos.readback_memexport=false",
                                        // A frame goes to the GPU in one piece. The driver takes the first part of the next
                                        // one only when the last is drawn, and the game's frame waited for that: 30 fps in 4K.
                                        "--gpu.vulkan.submit_on_primary_buffer_end=false"};
  if (access(ui.c_str(), R_OK) == 0) arguments.push_back("--title.game_vfs_overlay=" + ui);
  int scale = 2;
  bool online = true;
  std::ifstream extra(user + "/args.txt");
  for (std::string line; std::getline(extra, line);) {
    if (line.starts_with("--")) {
      arguments.push_back(line.substr(0, line.find_last_not_of("\r ") + 1));
    } else if (line.starts_with("scale=") && line.size() > 6 && line[6] >= '1' && line[6] <= '3') {
      scale = line[6] - '0';
    } else if (line.starts_with("tutorial=1")) {
      setenv("EDEN_TUTORIAL", "1", 1);
    } else if (line.starts_with("test_menu=1")) {
      setenv("EDEN_TEST_MENU", "1", 1);
      setenv("REX_DRAW_RECORD", (user + "/frame").c_str(), 0);  // the menu's records
      setenv("REX_FLASH_RECORD", (user + "/flash").c_str(), 0);  // single white frames, by themselves
    } else if (line.starts_with("skip_intro=1")) {
      setenv("EDEN_SKIP_INTRO", "1", 1);
    } else if (line.starts_with("online=0")) {
      online = false;  // no leaderboards, and the profile name stays on the console
    } else if (line.starts_with("server=https://")) {  // another server than the one the app was built for
      setenv("EDEN_SERVER", line.substr(7, line.find_last_not_of("\r ") - 6).c_str(), 1);
    } else if (line.starts_with("rumble=")) {
      setenv("E4_RUMBLE", line.c_str() + 7, 1);  // percent, read by the engine's PS5 pad driver
    }
  }
  if (online) setenv("EDEN_ONLINE_FOLDER", user.c_str(), 1);
  arguments.push_back("--gpu.resolution_scale_x=" + std::to_string(scale));
  arguments.push_back("--gpu.resolution_scale_y=" + std::to_string(scale));
  std::vector<char*> argv;
  for (std::string& argument : arguments) argv.push_back(argument.data());
  argv.push_back(nullptr);
  pthread_t watch;
  if (pthread_create(&watch, nullptr, Watch, nullptr) == 0) pthread_detach(watch);
  const int code = rex::app::detail::RunGuarded([&] {
    return rex::app::detail::RunEntry(&Entry, rex::CLIArgList::Parse(static_cast<int>(argv.size()) - 1, argv.data()));
  });
  if (code != 0) Notify("%s stopped with code %d. See userdata/logs.", kTitle, code);
  ExitTitle();
}
