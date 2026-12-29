// eden - project hooks: frame rate log and scripted input for tests.
//   EDEN_FPS=1     logs frames per second every 5 s
//   EDEN_SKIP_INTRO=1  no logos, prologue or opening movie, without a press (skip_intro=1 on the console)
//   EDEN_TUTORIAL=1    the tutorials in the middle of play, as the game had them (tutorial=1 on the console)
//   EDEN_TEST_MENU=1   the test menu (test_menu=1 on the console)
//   REX_DRAW_RECORD=PATH  where the test menu records a frame
//   EDEN_NO_DEATH=1    for tests: nothing hurts the player after the first hit
//   EDEN_FINISH=SECONDS  for tests on the PC: the stage counts as cleared from this game time on
//   EDEN_INPUT     pad input by game time (frames shown / 60, the same at any speed), as "20:start 25-26:a+right 60-300:auto"
//                  a single time is held for 0.2 s; auto circles the cursor, locks on with A and lets go
#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <time.h>

#include <rex/test_events.h>
#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>
#include <rex/ui/ui_system.h>

#include <imgui.h>

#include "generated/default/eden_funcs.h"
#include "src/eden_hooks.h"
#include "src/logo.h"
#include "src/online.h"

namespace {

double Now() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

std::atomic<int> g_frames{0};
constexpr unsigned kSkipButtons = 0x1010;  // A and Start
std::atomic<bool> g_skip_pressed{false};
std::atomic<bool> g_no_death{std::getenv("EDEN_NO_DEATH") != nullptr};

// The test menu, only with EDEN_TEST_MENU: hold LB and RB (L1 and R1) and press Start (Options). While it shows, the game
// gets no input.
bool HasTestMenu() {
  static const bool has = [] {
    const char* text = std::getenv("EDEN_TEST_MENU");
    return text && *text == '1';
  }();
  return has;
}
struct Start { const char* name; u32 stage, area; };  // guest addresses of the game's own names; area 0: the whole stage
constexpr Start kStarts[] = {
    {"Matrix, whole stage", 0x82407420, 0x00000000},
    {"Matrix, from area 2", 0x82407420, 0x8240711B},
    {"Matrix, from area 3", 0x82407420, 0x8240712B},
    {"Matrix, from area 5", 0x82407420, 0x8240713B},
    {"Matrix, area 6 (boss)", 0x82407420, 0x8240710B},
    {"Evolution, whole stage", 0x82409250, 0x00000000},
    {"Evolution, from area 2", 0x82409250, 0x82407212},
    {"Evolution, from area 3", 0x82409250, 0x82407226},
    {"Evolution, area 4 (boss)", 0x82409250, 0x82407202},
    {"Beauty, whole stage", 0x824080B4, 0x00000000},
    {"Beauty, from area 2", 0x824080B4, 0x824071A3},
    {"Beauty, from area 3", 0x824080B4, 0x824071B3},
    {"Beauty, area 4 (boss)", 0x824080B4, 0x82407193},
    {"Passion, whole stage", 0x8240A55C, 0x00000000},
    {"Passion, from area 3", 0x8240A55C, 0x824072C4},
    {"Passion, from area 4", 0x8240A55C, 0x824072D8},
    {"Passion, from area 7", 0x8240A55C, 0x824072EC},
    {"Passion, from area 5", 0x8240A55C, 0x824072FC},
    {"Passion, area 6 (boss)", 0x8240A55C, 0x824072A0},
    {"Journey, whole stage", 0x8240BDA4, 0x00000000},
    {"Journey, from area 2", 0x8240BDA4, 0x82407374},
    {"Journey, from area 3", 0x8240BDA4, 0x82407388},
    {"Journey, from area 4", 0x8240BDA4, 0x8240739C},
    {"Journey, from area 5", 0x8240BDA4, 0x824073AC},
    {"Journey, area 6 (boss)", 0x8240BDA4, 0x82407364},
};
constexpr int kStartCount = sizeof(kStarts) / sizeof(kStarts[0]);
constexpr int kNoDeathRow = kStartCount + 1, kRecordRow = kStartCount + 2, kRows = kStartCount + 3;  // row 0: normal game
std::atomic<bool> g_menu{false};
std::atomic<int> g_row{0}, g_start{0};  // g_start: 0 or the row of a start that replaces the next stages
std::atomic<double> g_recorded_at{-100};
std::atomic<bool> g_helped{false};  // this stage: another start, or no damage at any time in it

void TellEngine(const char* text) {  // through a file that it looks for once a frame
  const char* path = std::getenv("REX_DRAW_RECORD");
  if (!path) return;
  const std::string at = std::string(path) + ".now", part = at + ".part";
  if (std::FILE* file = std::fopen(part.c_str(), "wb")) {
    std::fputs(text, file);
    std::fclose(file);
    std::rename(part.c_str(), at.c_str());
  }
}

void MenuPress(unsigned pressed) {
  if (pressed & 0x2000) g_menu = false;  // B, Circle
  int row = g_row;
  if (pressed & 1) row = (row + kRows - 1) % kRows;
  if (pressed & 2) row = (row + 1) % kRows;
  g_row = row;
  if (!(pressed & 0x1000)) return;
  if (row <= kStartCount) {
    g_start = row;
    g_menu = false;
  } else if (row == kNoDeathRow) {
    g_no_death = !g_no_death;
  } else {
    TellEngine("record");
    g_recorded_at = Now();
    g_menu = false;
  }
}

class TestMenu final : public rex::ui::DialogBase {
 public:
  bool NeedsContinuousPaint() const override { return LogoPlays() || g_menu || Now() - g_recorded_at < 3; }
  bool Draw(ImGuiIO& io) override {
    LogoDraw();
    const bool note = Now() - g_recorded_at < 3 && Now() - g_recorded_at > 0.3;
    if (!g_menu && !note) return true;
    const float scale = io.DisplaySize.y / 720.0f;
    ImGui::SetNextWindowPos(ImVec2(60 * scale, 40 * scale));
    ImGui::SetNextWindowBgAlpha(0.9f);
    if (ImGui::Begin("##eden_test", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize)) {
      ImGui::SetWindowFontScale(1.5f * scale);
      if (!g_menu) {
        ImGui::TextUnformatted("Recorded");
      } else {
        ImGui::TextUnformatted("TEST MENU   Up/Down, Cross: choose, Circle: close");
        ImGui::TextUnformatted("A start applies to the next stage you begin, whichever you pick.");
        ImGui::Separator();
        for (int row = 0; row < kRows; ++row) {
          std::string text = row == g_row ? "> " : "  ";
          if (row == 0) text += "Normal game";
          else if (row <= kStartCount) text += kStarts[row - 1].name;
          else if (row == kNoDeathRow) text += g_no_death ? "No damage: ON" : "No damage: off";
          else text += "Record this frame (for a graphics fault on screen)";
          if (row == g_start) text += "   [on]";
          if (row == kNoDeathRow) ImGui::Separator();
          ImGui::TextColored(row == g_row ? ImVec4(0.4f, 0.95f, 1, 1) : ImVec4(0.8f, 0.8f, 0.8f, 1), "%s", text.c_str());
        }
      }
    }
    ImGui::End();
    return true;
  }
};

struct Press {
  double from = 0, to = 0;
  unsigned buttons = 0;
  bool rt = false, lt = false, automatic = false;
  int lx = 0, ly = 0, rx = 0;
};

std::vector<Press> ParseInput(const char* text) {
  constexpr struct { const char* name; unsigned bit; } kButtons[] = {
      {"up", 1}, {"down", 2}, {"left", 4}, {"right", 8}, {"start", 0x10}, {"back", 0x20}, {"ls", 0x40}, {"rs", 0x80},
      {"lb", 0x100}, {"rb", 0x200}, {"a", 0x1000}, {"b", 0x2000}, {"x", 0x4000}, {"y", 0x8000}};
  std::vector<Press> all;
  std::istringstream words(text);
  for (std::string word; words >> word;) {
    Press press;
    const size_t colon = word.find(':');
    if (colon == std::string::npos) continue;
    char* end = nullptr;
    press.from = std::strtod(word.c_str(), &end);
    press.to = *end == '-' ? std::strtod(end + 1, nullptr) : press.from + 0.2;
    std::istringstream names(word.substr(colon + 1));
    for (std::string name; std::getline(names, name, '+');) {
      for (const auto& button : kButtons) press.buttons |= name == button.name ? button.bit : 0;
      press.rt |= name == "rt";
      press.lt |= name == "lt";
      press.automatic |= name == "auto";
      press.lx += name == "lx" ? 32767 : name == "-lx" ? -32767 : 0;
      press.ly += name == "ly" ? 32767 : name == "-ly" ? -32767 : 0;
      press.rx += name == "rx" ? 32767 : name == "-rx" ? -32767 : 0;
    }
    all.push_back(press);
  }
  return all;
}

}  // namespace

int EdenFrames() { return g_frames; }

void EdenAddTestMenu(rex::ui::IUISystem& ui) {
  static bool added = false;
  if (!added) ui.AddDialog(std::make_unique<TestMenu>());
  added = true;
}

// XInputGetState(user, state)
REX_EXTERN(__imp__sub_8316E210);
REX_HOOK_RAW(sub_8316E210) {
  static const std::vector<Press> script = ParseInput(std::getenv("EDEN_INPUT") ? std::getenv("EDEN_INPUT") : "");
  const u32 user = ctx.r3.u32, state = ctx.r4.u32;
  __imp__sub_8316E210(ctx, base);
  if (user != 0 || state == 0 || ctx.r3.u32 != 0) return;
  struct WatchPress {  // when the script below is done
    u8* base;
    u32 state;
    ~WatchPress() {
      static unsigned before = 0xFFFF;
      static bool waits = false;  // for every button to be let go after the menu
      const unsigned now = REX_LOAD_U16(state + 4);
      const bool shoulders = HasTestMenu() && (now & 0x300) == 0x300, was_open = g_menu;
      if (was_open) MenuPress(now & ~before);
      if (shoulders && now & ~before & 0x10) g_menu = !was_open;
      if (was_open || g_menu) waits = true;
      if (waits && !g_menu && now == 0) waits = false;
      if (waits || shoulders) REX_STORE_U16(state + 4, static_cast<u16>(waits ? 0 : now & ~0x10u));
      if (waits) {
        REX_STORE_U16(state + 6, 0);
        REX_STORE_U32(state + 8, 0);
        REX_STORE_U32(state + 12, 0);
        before = now;
        return;
      }
      if (now & ~before & kSkipButtons) g_skip_pressed = true;
      before = now;
    }
  } const press{base, state};
  if (script.empty()) return;
  const double at = g_frames / 60.0;
  unsigned buttons = REX_LOAD_U16(state + 4);
  for (const Press& press : script) {
    if (at < press.from || at >= press.to) continue;
    buttons |= press.buttons;
    int lx = press.lx, ly = press.ly;
    if (press.automatic && !std::getenv("REX_DRAW_NOW")) {
      lx = static_cast<int>(std::sin(at * 2.1) * 26000);
      ly = static_cast<int>(std::sin(at * 1.3) * 22000);
      if (std::fmod(at, 1.2) < 0.9) buttons |= 0x1000;
    }
    if (press.lt) REX_STORE_U8(state + 6, 255);
    if (press.rt) REX_STORE_U8(state + 7, 255);
    if (lx) REX_STORE_U16(state + 8, static_cast<u16>(lx));
    if (ly) REX_STORE_U16(state + 10, static_cast<u16>(ly));
    if (press.rx) REX_STORE_U16(state + 12, static_cast<u16>(press.rx));
  }
  REX_STORE_U16(state + 4, static_cast<u16>(buttons));
  REX_STORE_U32(state, static_cast<u32>(at * 1000));  // a new packet each time
}

// Registers a whole number that can be tuned: r5 is its name, r6 where it is, r7 its default. After a hit, nothing hurts
// the player for no_damage_count frames.
static std::atomic<u32> g_no_damage{0};
constexpr u32 kNeverHurt = 0x3FFFFFFF;
REX_EXTERN(__imp__sub_82AB7FD0);
REX_HOOK_RAW(sub_82AB7FD0) {
  constexpr char kName[] = "no_damage_count";
  if (std::memcmp(base + ctx.r5.u32, kName, sizeof(kName)) == 0) g_no_damage = ctx.r6.u32;
  __imp__sub_82AB7FD0(ctx, base);
}

// The menus without their Kinect entries. The game's tables of entries, 592 bytes each: the name first, the names of the
// neighbours at 0x180 (right, left, up, down), and the place on the screen of the icon, the label and the area to point at.
namespace {
constexpr u32 kNeighbours = 0x180, kPlaces[] = {0xC0, 0x1A0, 0x1F0};
constexpr bool kLabel[] = {false, true, false};  // which of the places is the label's, below the others

struct Entry {
  u32 at;
  const char* name;
  float x, y, label;  // where it goes; the x of a Kinect entry is far off the screen
  u32 neighbours[4];  // the entries beside it, by their address in the table
};
constexpr float kAway = 5000;
constexpr Entry kEntries[] = {
    // main menu
    {0x8331A500, "zero_top_difficulty", 334, 459, 528, {0x8331A750, 0, 0, 0}},
    {0x8331A750, "zero_top_leaderboard", 538, 490, 558, {0x8331A9A0, 0x8331A500, 0, 0}},
    {0x8331A9A0, "zero_top_extra", 742, 490, 558, {0x8331ABF0, 0x8331A750, 0, 0}},
    {0x8331ABF0, "zero_top_options", 946, 459, 528, {0, 0x8331A9A0, 0, 0}},
    {0x8331AE40, "zero_top_kinect", kAway, 446, 515, {0, 0x8331ABF0, 0, 0}},
    // pause
    {0x83316B30, "pause_logout", 426, 308, 384, {0x83316D80, 0, 0, 0}},
    {0x83316D80, "pause_options", 640, 308, 384, {0x83317220, 0x83316B30, 0, 0}},
    {0x83316FD0, "pause_kinect", kAway, 308, 384, {0x83317220, 0x83316D80, 0, 0}},
    {0x83317220, "pause_continue", 854, 308, 384, {0, 0x83316D80, 0, 0}},
};

void LeaveOutKinect(u8* base) {
  const auto named = [&](u32 at, const char* name) {
    const u32 text = REX_LOAD_U32(at);
    return text >= 0x82000000 && text < 0x83500000 && std::strcmp(reinterpret_cast<const char*>(base + text), name) == 0;
  };
  for (const Entry& entry : kEntries) {
    if (!named(entry.at, entry.name)) {
      REXLOG_WARN("eden: the menus are not as expected at {:08X}, their Kinect entries stay", entry.at);
      return;
    }
  }
  for (const Entry& entry : kEntries) {
    for (int i = 0; i < 3; ++i) {
      REX_STORE_U32(entry.at + kPlaces[i], std::bit_cast<u32>(entry.x));
      REX_STORE_U32(entry.at + kPlaces[i] + 4, std::bit_cast<u32>(kLabel[i] ? entry.label : entry.y));
    }
    for (u32 i = 0; i < 4; ++i) REX_STORE_U32(entry.at + kNeighbours + i * 4, entry.neighbours[i] ? REX_LOAD_U32(entry.neighbours[i]) : 0);
  }
  // Leaderboards: the choices with the controller above those with Kinect, twice, and side by side for Hope.
  constexpr u32 kModes = 0x83323B50, kSize = 0x250;
  for (u32 at = kModes; at <= 0x833254C0; at += kSize) {
    const u32 text = REX_LOAD_U32(at);
    if (text < 0x82000000 || text >= 0x83500000 || std::strncmp(reinterpret_cast<const char*>(base + text), "leaderboard_mode_", 17) != 0) return;
  }
  const auto kinect = [&](u32 name) { return name && std::strstr(reinterpret_cast<const char*>(base + name), "_kinect_") != nullptr; };
  for (u32 at = kModes; at <= 0x833254C0; at += kSize) {
    if (kinect(REX_LOAD_U32(at))) {
      for (const u32 place : kPlaces) REX_STORE_U32(at + place, std::bit_cast<u32>(kAway));
      continue;
    }
    const bool alone = kinect(REX_LOAD_U32(at + kNeighbours));
    for (const u32 place : kPlaces) {
      REX_STORE_U32(at + place + 4, std::bit_cast<u32>(308.0f));
      if (alone) REX_STORE_U32(at + place, std::bit_cast<u32>(640.0f));
    }
    for (u32 i = 0; i < 4; ++i) {
      if (kinect(REX_LOAD_U32(at + kNeighbours + i * 4))) REX_STORE_U32(at + kNeighbours + i * 4, 0);
    }
  }
}
}  // namespace

// The function that hands a finished frame to the display
REX_EXTERN(__imp__sub_82E658D0);
REX_HOOK_RAW(sub_82E658D0) {
  if (const u32 at = g_no_damage) {
    static u32 original = 0;
    const u32 now = REX_LOAD_U32(at);
    if (now != kNeverHurt) original = now;
    if (g_no_death && now != kNeverHurt) REX_STORE_U32(at, kNeverHurt);
    if (!g_no_death && now == kNeverHurt) REX_STORE_U32(at, original);
  }
  if (g_no_death) g_helped = true;
  static bool changed = false;
  if (!changed) LeaveOutKinect(base);
  changed = true;
  EdenOnlineFrame(base);
  if (rex::AreTestEventsOn()) rex::AddTestEvent("game hands over its frame");
  __imp__sub_82E658D0(ctx, base);
  if (rex::AreTestEventsOn()) rex::AddTestEvent("game starts its next frame");
  // EDEN_SLOW_FRAMES names a file for the frames that took longer than one and a half of the display's
  // Every start adds to it.
  static std::FILE* const slow = [] {
    const char* const path = std::getenv("EDEN_SLOW_FRAMES");
    std::FILE* const file = path ? std::fopen(path, "ab") : nullptr;
    if (!file) return file;
    char day[32] = {};
    const std::time_t now = std::time(nullptr);
    tm local = {};
    localtime_r(&now, &local);
    std::strftime(day, sizeof(day), "%Y-%m-%d %H:%M", &local);
    std::fprintf(file, "== started %s\n", day);
    std::fflush(file);
    return file;
  }();
  static double previous = Now();
  static int slow_frames = 0;
  if (const double now = Now(); slow) {
    if (now - previous > 0.025 && slow_frames < 5000) {
      timespec clock = {};
      tm day = {};
      clock_gettime(CLOCK_REALTIME, &clock);
      localtime_r(&clock.tv_sec, &day);
      std::fprintf(slow, "%02d:%02d:%02d.%03ld  %4.0f ms  game time %.1f s\n", day.tm_hour, day.tm_min, day.tm_sec, clock.tv_nsec / 1000000, (now - previous) * 1000, g_frames / 60.0);
      ++slow_frames;
      std::fflush(slow);
    }
    previous = now;
  }
  if (const char* dump = std::getenv("EDEN_DUMP"); dump && g_frames == 2400) {  // for tests: the program and its data, at 40 s
    if (std::FILE* file = std::fopen(dump, "wb")) {
      std::fwrite(base + 0x82000000, 1, 0x1500000, file);
      std::fclose(file);
    }
  }
  static const bool log = std::getenv("EDEN_FPS") != nullptr;
  static double from = Now();
  static int frames = 0;
  ++frames;
  ++g_frames;
  if (const double now = Now(); log && now - from >= 5) {
    std::fprintf(stderr, "[eden] %.1f fps at %.0f s of game time\n", frames / (now - from), g_frames / 60.0);
    from = now;
    frames = 0;
  }
}

// The start of the game: warnings, logos, title, prologue and opening movie are the states of one function.
namespace {
constexpr u32 kState = 0xE8, kPlayer = 0x138, kMovie = 0x13C, kPrologue = 0x1E4, kFade = 0x19C, kFadedOut = 2;
constexpr u32 kUbisoftPlays = 8, kBeforeQ = 9, kQPlays = 10, kProloguePlays = 11, kOpeningPlays = 13;
bool SkipAll() {
  static const bool skip = [] {
    const char* text = std::getenv("EDEN_SKIP_INTRO");
    return text && *text == '1';
  }();
  return skip;
}
bool g_in_start = false;
}  // namespace

REX_EXTERN(__imp__sub_82E01280);
REX_HOOK_RAW(sub_82E01280) {
  const u32 self = ctx.r3.u32, state = REX_LOAD_U32(self + kState);
  static u32 last = 0;
  static int since = 0;       // the frame in which the state began
  static bool done = false;  // one stop for each movie
  if (state != last) {
    static const bool trace = std::getenv("EDEN_TRACE_START") != nullptr;
    if (trace) std::fprintf(stderr, "[eden] start: state %u at %.2f s, timer %.3f\n", state, g_frames / 60.0, std::bit_cast<f32>(REX_LOAD_U32(self + 124)));
    g_skip_pressed = false;  // a press from before does not count
    since = g_frames;
    done = false;
  }
  last = state;
  // A movie opens in a thread that starts others. Stopped in that moment, it never ended once, and the game waited for it.
  const bool ready = g_frames - since >= 45 && !done;
  const bool pressed = ready && g_skip_pressed.exchange(false);
  const bool movie = state == kUbisoftPlays || state == kQPlays || state == kOpeningPlays;
  const bool logo = movie && state != kOpeningPlays;
  const u32 player = REX_LOAD_U32(self + kPlayer), prologue = REX_LOAD_U32(self + kPrologue);
  // zefie's logo goes between the two others. Ubisoft's last picture fades out first, then the start waits before it opens Q's.
  if (state == kBeforeQ && REX_LOAD_U32(self + kFade) == kFadedOut && !SkipAll()) {
    static bool started = false;
    static int since_logo = 0;
    if (!started) g_skip_pressed = false;  // a press during the fade does not count
    started = true;
    LogoStart();
    if (LogoPlays() && since_logo++ > 0 && (pressed || g_skip_pressed.exchange(false))) LogoStop();
    if (LogoPlays()) return;
  }
  // The warnings before the logos stay up by a timer. A press ends one, nothing skips them on its own.
  if ((state == 1 || state == 3 || state == 5) && pressed) {
    done = true;
    REX_STORE_U32(self + 124, std::bit_cast<u32>(1000.0f));
  }
  // The opening movie is also what an idle title screen shows, so only a press ends that.
  if (movie && player && ready && (pressed || (logo && SkipAll()))) {
    done = true;
    const PPCContext before = ctx;
    ctx.r3.u64 = player;
    ctx.r4.u64 = REX_LOAD_U32(self + kMovie);
    REX_CALL_INDIRECT_FUNC(REX_LOAD_U32(REX_LOAD_U32(player) + 52));  // stop, as the game's own skip does
    ctx = before;
    std::fprintf(stderr, "[eden] skipped the movie of state %u\n", state);
  } else if (state == kProloguePlays && prologue && pressed) {
    done = true;
    const PPCContext before = ctx;
    ctx.r3.u64 = prologue;
    REX_CALL_INDIRECT_FUNC(REX_LOAD_U32(REX_LOAD_U32(prologue) + 8));  // as the game does at its end
    ctx = before;
    REX_STORE_U32(self + kPrologue, 0);
    std::fprintf(stderr, "[eden] skipped the prologue\n");
  }
  g_in_start = true;
  __imp__sub_82E01280(ctx, base);
  g_in_start = false;
}

// Whether the save has a mark. The start asks for 274, the opening movie was played, and then goes past prologue and movie.
REX_EXTERN(__imp__sub_82D68FC0);
REX_HOOK_RAW(sub_82D68FC0) {
  constexpr u32 kPlayedOpening = 274;
  if (g_in_start && ctx.r4.u32 == kPlayedOpening && SkipAll()) {
    ctx.r3.u64 = 1;
    return;
  }
  __imp__sub_82D68FC0(ctx, base);
}

// A cue in a stage's timeline that shows a piece of the tutorial: most stop the game until a press, some are a hint on
// the side. The tutorial in the Options menu is another screen and stays.
REX_EXTERN(__imp__sub_829AB0B8);
REX_HOOK_RAW(sub_829AB0B8) {
  static const bool show = [] {
    const char* text = std::getenv("EDEN_TUTORIAL");
    return text && *text == '1';
  }();
  if (show) {
    __imp__sub_829AB0B8(ctx, base);
    return;
  }
  std::fprintf(stderr, "[eden] left out a tutorial at %.1f s of game time\n", g_frames / 60.0);
}

// The Xbox's sound decoder has 320 slots. A sound (r3: number of streams, flags, streams of 96 bytes with the slot's
// address at 64) gets its slots when it starts and gives them back when it stops. The game crashed on sounds without one:
// the engine's copy-back of shader exports had put old memory over them (2026-12-28; it is off now, see main_ps5.cpp).
// Should such a sound turn up again, it stays silent and is reported.
namespace {
std::atomic<int> g_sounds_started{0}, g_sounds_stopped{0};

bool HasSlots(u8* base, u32 sound) {
  const u32 count = REX_LOAD_U32(sound), streams = REX_LOAD_U32(sound + 8);
  for (u32 i = 0; i < count && i < 64; ++i) {
    if (REX_LOAD_U32(streams + i * 96 + 64) == 0) return false;
  }
  return true;
}
}  // namespace

REX_EXTERN(__imp__sub_82E84650);  // get slots
REX_HOOK_RAW(sub_82E84650) {
  const u32 sound = ctx.r3.u32;
  __imp__sub_82E84650(ctx, base);
  ++g_sounds_started;
  if (ctx.r3.s32 < 0) {
    REXLOG_WARN("eden: no decoder slot for sound {:08X}: {:08X} ({} started, {} stopped)", sound, ctx.r3.u32, g_sounds_started.load(), g_sounds_stopped.load());
  }
}

REX_EXTERN(__imp__sub_82E84760);  // give them back
REX_HOOK_RAW(sub_82E84760) {
  __imp__sub_82E84760(ctx, base);
  ++g_sounds_stopped;
}

REX_EXTERN(__imp__sub_82E84FE8);  // hand the changes to the decoder
REX_HOOK_RAW(sub_82E84FE8) {
  const u32 sound = ctx.r3.u32;
  if (HasSlots(base, sound)) {
    __imp__sub_82E84FE8(ctx, base);
    return;
  }
  std::string text;
  const u32 streams = REX_LOAD_U32(sound + 8);
  for (u32 i = 0; i < 24; ++i) text += std::format(" {:08X}", REX_LOAD_U32(streams + i * 4));
  REXLOG_WARN("eden: a sound without a decoder slot: {:08X}, {} streams, flags {:08X}, caller {:08X}, {} started, {} stopped, first stream{}", sound,
               REX_LOAD_U32(sound), REX_LOAD_U32(sound + 4), static_cast<u32>(ctx.lr), g_sounds_started.load(), g_sounds_stopped.load(), text);
  REX_STORE_U32(sound + 4, REX_LOAD_U32(sound + 4) & ~0x20000u);  // no longer open for changes, as the original leaves it
}

// The stage manager's request for a stage. r4: stage, r5: folder (0: the same), r6: area start file ("area56") or 0
REX_EXTERN(__imp__sub_82D89180);
REX_HOOK_RAW(sub_82D89180) {
  const auto text = [&](u32 at) { return at ? reinterpret_cast<const char*>(base + at) : "-"; };
  const std::string asked = text(ctx.r4.u32);
  g_helped = g_start > 0;
  if (const int start = g_start; start > 0 && (asked == "matrix" || asked == "evolution" || asked == "beauty" || asked == "passion" || asked == "journey")) {
    ctx.r4.u64 = kStarts[start - 1].stage;
    ctx.r5.u64 = 0;
    ctx.r6.u64 = kStarts[start - 1].area;
  }
  REXLOG_INFO("eden: stage {}, area {}, asked for {}, at {:.1f} s of game time", text(ctx.r4.u32), text(ctx.r6.u32), asked, g_frames / 60.0);
  __imp__sub_82D89180(ctx, base);
}

// The leaderboards without their Friends tab: nobody has friends here. The tabs are 0 My Score, 1 Local, 2 Friends, 3 Weekly
// and 4 Overall, with the shown one at +288.
namespace {
constexpr u32 kTab = 288, kTabNames = 0x833805A0;
}
// Goes to the next tab, or with r4 to the one before
REX_EXTERN(__imp__sub_82DFA2B0);
REX_HOOK_RAW(sub_82DFA2B0) {
  const u32 self = ctx.r3.u32, tab = REX_LOAD_U32(self + kTab);
  const bool skips = REX_LOAD_U8(self + 420) != 0 && tab == ((ctx.r4.u32 & 0xFF) ? 3u : 1u);
  if (skips) REX_STORE_U32(self + kTab, 2);
  __imp__sub_82DFA2B0(ctx, base);
  if (skips && REX_LOAD_U32(self + kTab) == 2) REX_STORE_U32(self + kTab, tab);  // it was busy and did not move
}
// Writes the names of the tab and its neighbours
REX_EXTERN(__imp__sub_82DF7C70);
REX_HOOK_RAW(sub_82DF7C70) {
  const u32 tab = REX_LOAD_U32(ctx.r3.u32 + kTab), friends = REX_LOAD_U32(kTabNames + 8);
  if (tab == 1) REX_STORE_U32(kTabNames + 8, REX_LOAD_U32(kTabNames + 12));
  if (tab == 3) REX_STORE_U32(kTabNames + 8, REX_LOAD_U32(kTabNames + 4));
  __imp__sub_82DF7C70(ctx, base);
  REX_STORE_U32(kTabNames + 8, friends);
}

bool EdenResultCounts() { return !g_helped || std::getenv("EDEN_FINISH"); }

#if !REX_PLATFORM_PS5
// CheckStageClear: byte 20 says that the stage is cleared
REX_EXTERN(__imp__sub_82D5B648);
REX_HOOK_RAW(sub_82D5B648) {
  static const char* const finish = std::getenv("EDEN_FINISH");
  if (finish && g_frames / 60.0 > std::atof(finish)) REX_STORE_U8(ctx.r3.u32 + 20, 1);
  __imp__sub_82D5B648(ctx, base);
}
#endif
