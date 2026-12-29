// Online leaderboards. The game reads and writes them as it did on Xbox LIVE; its requests go to the server in ../server
// instead.
//   scores:   sub_82D72AE8 queues them in <folder>/online/<profile>_scores.txt, and a thread sends them
//   rankings: XEnumerate on a stats enumerator, and XUserReadStats, are filled from the server
//   player:   <folder>/online/<profile>.txt holds "id key name", then the profile name it was made from
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <random>
#include <sys/stat.h>
#include <vector>

#include <rex/logging/log_category.h>
#include <rex/platform.h>
#include <rex/ppc/hook.h>

#include "src/online.h"
#include "src/eden_hooks.h"
#include "src/online_host.h"

#ifndef EDEN_SERVER_URL
#define EDEN_SERVER_URL ""  // from .env, see .env.example
#endif
#include "generated/default/eden_funcs.h"

namespace {

using namespace std::chrono_literals;

// From the leaderboard schema in the game's own data. Boards for Kinect are left out: nobody can play them here.
constexpr u32 kBoards[] = {11, 12, 22, 25, 26, 29, 30, 33, 34, 37, 38, 41, 44, 45, 48, 49, 52, 53, 56, 57, 62, 64};
bool IsBoard(u32 id) { return std::find(std::begin(kBoards), std::end(kBoards), id) != std::end(kBoards); }

constexpr u32 kPending = 997;
constexpr u32 kFailed = 1627;
constexpr u32 kErrorTimeout = 0x80072EE2;
constexpr u32 kErrorAborted = 0x800703E3;
constexpr u64 kOtherPlayers = 0x0009000000000000ull;

template <typename T>
T Load(const u8* p) {
  T value = 0;
  for (size_t i = 0; i < sizeof(T); ++i) value = static_cast<T>((static_cast<u64>(value) << 8) | p[i]);
  return value;
}
template <typename T>
void Store(u8* p, T value) {
  for (size_t i = sizeof(T); i-- > 0; value = static_cast<T>(static_cast<u64>(value) >> 8)) p[i] = static_cast<u8>(value);
}

std::vector<std::string> Split(const std::string& text, char separator) {
  std::vector<std::string> parts(1);
  for (char c : text) {
    if (c == separator) parts.emplace_back();
    else parts.back() += c;
  }
  return parts;
}

struct View {
  u32 board = 0;
  std::vector<u16> columns;
};
struct Read {
  enum Kind { kTop, kAround, kPlayers };
  Kind kind = kTop;
  u32 handle = 0, buffer = 0, size = 0, overlapped = 0;
  u32 rows = 0, start = 1;
  std::vector<View> views;
  std::vector<u64> players;  // kPlayers: one row for each
};

struct Score {
  u32 board;
  i64 rating;
  std::string columns;
};

class Online {
 public:
  bool SignedIn() const { return signed_in_.load(std::memory_order_acquire); }
  /** Called every frame. Starts the threads once the game is up. */
  void Frame(u8* base) {
    if (started_) return;
    started_ = true;
    base_ = base;
    const char* folder = std::getenv("EDEN_ONLINE_FOLDER");
    if (!folder || !*folder) return;
    folder_ = std::string(folder) + "/online";
    mkdir(folder_.c_str(), 0777);
    profile_ = eden::ProfileName();
    file_ = eden::ProfileId();
    if (const char* server = std::getenv("EDEN_SERVER"); server && *server && server_ != server) {
      // Another server gets a key of its own. It could play as this player on the first one if it saw that key.
      server_ = server;
      u32 hash = 2166136261u;
      for (const char c : server_) hash = (hash ^ static_cast<u8>(c)) * 16777619u;
      char text[10];
      std::snprintf(text, sizeof(text), "_%08x", hash);
      file_ += text;
    }
    if (server_.empty()) return;  // built without a server
    LoadPlayer();
    LoadScores();
    {
      // The game opens its leaderboards at once. Registering goes on behind them.
      std::lock_guard lock(mutex_);
      if (name_.empty()) name_ = profile_;
      enabled_ = true;
    }
    signed_in_.store(true, std::memory_order_release);
    std::thread([this] { SendLoop(); }).detach();
    std::thread([this] { ReadLoop(); }).detach();
  }

  void AddScore(u32 board, i64 rating, std::string columns) {
    std::lock_guard lock(mutex_);
    if (!enabled_) return;
    scores_.push_back({board, rating, std::move(columns)});
    if (scores_.size() > 200) scores_.pop_front();
    SaveScoresLocked();
    wake_.notify_all();
  }

  void AddEnumerator(Read read) {
    std::lock_guard lock(mutex_);
    enumerators_[read.handle] = std::move(read);
  }

  /** XUserReadStats. False when online is off. */
  bool AddRead(Read read) {
    std::lock_guard lock(mutex_);
    if (!enabled_) return false;
    Store<u32>(base_ + read.overlapped, kPending);
    reads_.push_back(std::move(read));
    wake_.notify_all();
    return true;
  }

  /** True when the handle is a ranking, which then completes later. */
  bool Enumerate(u32 handle, u32 buffer, u32 size, u32 overlapped) {
    std::lock_guard lock(mutex_);
    const auto found = enumerators_.find(handle);
    if (found == enumerators_.end() || !overlapped) return false;
    Read read = found->second;
    read.buffer = buffer;
    read.size = size;
    read.overlapped = overlapped;
    Store<u32>(base_ + overlapped, kPending);
    reads_.push_back(std::move(read));
    wake_.notify_all();
    return true;
  }

  bool Cancel(u32 overlapped) {
    std::lock_guard lock(mutex_);
    bool found = false;
    if (active_ && active_->overlapped == overlapped) {
      active_ = nullptr;
      found = true;
    }
    found |= std::erase_if(reads_, [&](const Read& read) { return read.overlapped == overlapped; }) > 0;
    if (found) FinishLocked(overlapped, kErrorAborted, 0);
    return found;
  }

  void Close(u32 handle) {
    std::lock_guard lock(mutex_);
    if (!enumerators_.erase(handle)) return;
    if (active_ && active_->handle == handle) active_ = nullptr;
    std::erase_if(reads_, [&](const Read& read) { return read.handle == handle; });
  }

 private:
  void LoadPlayer() {
    std::ifstream file(folder_ + "/" + file_ + ".txt");
    std::string id, key, name;
    if (!(file >> id >> key >> std::ws)) return;
    std::getline(file, name);
    std::getline(file, registered_as_);
    if (key.size() == 64 && !name.empty()) SignIn(std::strtoull(id.c_str(), nullptr, 10), key, name);
  }

  void SignIn(u64 id, std::string key, std::string name) {
    std::lock_guard lock(mutex_);
    player_ = id;
    key_ = std::move(key);
    name_ = std::move(name);
    REXLOG_INFO("online: signed in, player {}", id);
  }

  bool WriteFile(const std::string& name, const std::string& text) {
    const std::string path = folder_ + "/" + name, temporary = path + ".tmp";
    std::FILE* file = std::fopen(temporary.c_str(), "wb");
    if (!file) return false;
    bool good = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    good = std::fclose(file) == 0 && good;
    if (good && std::rename(temporary.c_str(), path.c_str()) == 0) return true;
    std::remove(temporary.c_str());
    REXLOG_ERROR("online: cannot write {}", name);
    return false;
  }

  void LoadScores() {
    std::ifstream file(folder_ + "/" + file_ + "_scores.txt");
    for (std::string line; std::getline(file, line);) {
      const auto parts = Split(line, ' ');
      if (parts.size() == 3) {
        scores_.push_back({static_cast<u32>(std::strtoul(parts[0].c_str(), nullptr, 10)),
                           std::strtoll(parts[1].c_str(), nullptr, 10), parts[2]});
      }
    }
  }

  void SaveScoresLocked() {
    std::string text;
    for (const Score& score : scores_) {
      text += std::to_string(score.board) + " " + std::to_string(score.rating) + " " + score.columns + "\n";
    }
    WriteFile(file_ + "_scores.txt", text);
  }

  /** The profile name, or with a number behind it when someone else has it. */
  std::string Candidate(int attempt) const {
    if (attempt == 0) return profile_;
    char number[8];
    std::snprintf(number, sizeof(number), "-%04u", static_cast<unsigned>(std::random_device{}() % 10000));
    return profile_.substr(0, 10) + number;
  }

  /** Registers under the profile name, or follows a change of it. Goes on until the server takes it. */
  void Register() {
    bool told = false;
    for (int attempt = 0;;) {
      std::string key, current;
      u64 id;
      {
        std::lock_guard lock(mutex_);
        key = key_;
        id = player_;
        current = name_;
      }
      // Someone else had the profile's name, so this player got a number. It may be free by now, so ask once.
      const bool settled = !key.empty() && registered_as_ == profile_;
      if (settled && current == profile_) return;
      const std::string name = Candidate(attempt);
      const eden::Response response = eden::Http(
          server_, key, (key.empty() ? "do=register&name=" : "do=rename&name=") + eden::UrlEncode(name));
      const auto lines = Split(response.text, '\n');
      if (response.status == 200 && lines[0] == "ok") {
        if (key.empty()) {
          const auto fields = Split(lines.size() > 1 ? lines[1] : "", '\t');
          if (fields.size() == 2 && fields[1].size() == 64) {
            id = std::strtoull(fields[0].c_str(), nullptr, 10);
            key = fields[1];
          }
        }
        if (!key.empty()) {
          registered_as_ = profile_;
          WriteFile(file_ + ".txt", std::to_string(id) + " " + key + " " + name + "\n" + profile_ + "\n");
          SignIn(id, key, name);
          eden::Tell("Leaderboards are on. Your scores are public under the name " + name + ".");
          return;
        }
      }
      if (settled && response.status != 401) return;  // the one with the number stays
      REXLOG_WARN("online: name: {} {}", response.status, lines[0]);
      if (response.status == 409 && ++attempt < 10) continue;
      if (response.status == 401 && !key.empty()) {
        Forget();
        continue;
      }
      if (response.status == 403) return;
      if (!told) eden::Tell("The leaderboard server is not answering. Scores are kept and sent later.");
      told = true;
      attempt = 0;
      std::this_thread::sleep_for(60s);
    }
  }

  /** The server no longer knows this player, as after a new database. */
  void Forget() {
    std::lock_guard lock(mutex_);
    key_.clear();
    player_ = 0;
  }

  void SendLoop() {
    Register();
    for (;;) {
      Score score;
      std::string key;
      {
        std::unique_lock lock(mutex_);
        wake_.wait(lock, [&] { return !scores_.empty(); });
        score = scores_.front();
        key = key_;
      }
      const eden::Response response =
          eden::Http(server_, key, "do=submit&board=" + std::to_string(score.board) + "&rating=" +
                                     std::to_string(score.rating) + "&cols=" + eden::UrlEncode(score.columns));
      REXLOG_INFO("online: score for board {}: {} {}", score.board, response.status,
                  Split(response.text, '\n')[0]);
      if (response.status == 200 || response.status == 422 || response.status == 404) {
        std::lock_guard lock(mutex_);
        if (!scores_.empty()) scores_.pop_front();
        SaveScoresLocked();
      } else if (response.status == 401) {
        Forget();
        Register();
      } else {
        std::this_thread::sleep_for(60s);  // kept, and sent again
      }
    }
  }

  void ReadLoop() {
    for (;;) {
      Read read;
      std::string key;
      {
        std::unique_lock lock(mutex_);
        wake_.wait(lock, [&] { return !reads_.empty(); });
        read = std::move(reads_.front());
        reads_.pop_front();
        active_ = &read;
        key = key_;
      }
      // One answer for each view: its lines, or nothing for a board the server does not have.
      std::vector<std::vector<std::string>> answers;
      bool good = true;
      for (const View& view : read.views) {
        answers.emplace_back();
        if (!IsBoard(view.board)) continue;
        if (read.kind != Read::kTop && key.empty()) continue;  // not registered yet, so no score of their own
        const u32 rows = read.kind == Read::kPlayers ? 1 : read.rows;
        const std::string body = (read.kind == Read::kTop ? "do=top&from=" + std::to_string(read.start) : "do=around") +
                                 "&board=" + std::to_string(view.board) + "&count=" + std::to_string(rows);
        const eden::Response response = eden::Http(server_, key, body);
        answers.back() = Split(response.text, '\n');
        REXLOG_INFO("online: board {}: {} {}, {} lines", view.board, response.status, answers.back()[0], answers.back().size());
        if (response.status != 200 || answers.back()[0] != "ok") {
          good = false;
          break;
        }
      }
      std::lock_guard lock(mutex_);
      if (!active_) continue;  // cancelled, and its memory may be gone
      active_ = nullptr;
      if (!good || !FillLocked(read, answers)) FinishLocked(read.overlapped, kErrorTimeout, 0);
    }
  }

  void FinishLocked(u32 overlapped, u32 error, u32 length) {
    u8* p = base_ + overlapped;
    Store<u32>(p + 4, length);
    Store<u32>(p + 24, error);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    Store<u32>(p, error ? kFailed : 0u);  // last: the game polls this
  }

  // XUSER_STATS_READ_RESULTS: views of 16 bytes, then for each view its rows of 48 and their columns of 24
  bool FillLocked(const Read& read, const std::vector<std::vector<std::string>>& answers) {
    if (read.size < ResultSize(read)) return false;
    u8* const out = base_ + read.buffer;
    std::memset(out, 0, read.size);
    u32 at = 8 + static_cast<u32>(read.views.size()) * 16;
    Store<u32>(out, static_cast<u32>(read.views.size()));
    Store<u32>(out + 4, read.buffer + 8);
    for (size_t v = 0; v < read.views.size(); ++v) {
      const View& view = read.views[v];
      const std::vector<std::string>& lines = answers[v];
      const u32 columns = static_cast<u32>(view.columns.size());
      const u32 rows_at = at, columns_at = at + read.rows * 48;
      at = columns_at + read.rows * columns * 24;
      u32 rows = 0;
      const auto begin_row = [&](u64 xuid) {
        u8* const row = out + rows_at + rows * 48;
        Store<u64>(row, xuid);
        Store<u32>(row + 40, columns);
        Store<u32>(row + 44, read.buffer + columns_at + rows * columns * 24);
        for (u32 c = 0; c < columns; ++c) {
          u8* const column = out + columns_at + (rows * columns + c) * 24;
          Store<u16>(column, view.columns[c]);
          column[8] = 2;  // a 64-bit integer
        }
        ++rows;
        return row;
      };
      const auto fill_row = [&](u8* row, const std::vector<std::string>& fields) {
        Store<u32>(row + 8, static_cast<u32>(std::strtoul(fields[0].c_str(), nullptr, 10)));
        Store<u64>(row + 16, std::strtoull(fields[2].c_str(), nullptr, 10));
        std::strncpy(reinterpret_cast<char*>(row + 24), fields[3].c_str(), 15);
        for (const std::string& value : Split(fields[4], ',')) {
          const auto parts = Split(value, ':');
          if (parts.size() != 3) continue;
          for (u32 c = 0; c < columns; ++c) {
            if (view.columns[c] != std::strtoul(parts[0].c_str(), nullptr, 10)) continue;
            Store<u64>(base_ + Load<u32>(row + 44) + c * 24 + 16, std::strtoull(parts[2].c_str(), nullptr, 10));
          }
        }
      };
      // Players asked for by name get a row each, with rank 0 when they have no score.
      for (const u64 player : read.players) begin_row(player);
      for (size_t i = 2; i < lines.size(); ++i) {
        const auto fields = Split(lines[i], '\t');  // rank, id, rating, name, columns
        if (fields.size() != 5) continue;
        const u64 id = std::strtoull(fields[1].c_str(), nullptr, 10);
        const u64 xuid = id == player_ ? own_xuid.load() : kOtherPlayers | id;
        if (read.kind != Read::kPlayers) {
          if (rows < read.rows) fill_row(begin_row(xuid), fields);
          continue;
        }
        for (size_t p = 0; p < read.players.size(); ++p) {
          if (read.players[p] == xuid) fill_row(out + rows_at + p * 48, fields);
        }
      }
      u8* const head = out + 8 + v * 16;
      Store<u32>(head, view.board);
      Store<u32>(head + 4, lines.size() > 1 ? static_cast<u32>(std::strtoul(lines[1].c_str(), nullptr, 10)) : 0);
      Store<u32>(head + 8, rows);
      Store<u32>(head + 12, read.buffer + rows_at);
    }
    FinishLocked(read.overlapped, 0, read.kind == Read::kPlayers ? 0 : 1);
    return true;
  }

 public:
  static u32 ResultSize(const Read& read) {
    u32 size = 8;
    for (const View& view : read.views) size += 16 + read.rows * (48 + static_cast<u32>(view.columns.size()) * 24);
    return size;
  }

 public:
  std::atomic<u64> own_xuid{0};

 private:
  std::mutex mutex_;
  std::condition_variable wake_;
  std::atomic<bool> signed_in_{false};
  bool started_ = false, enabled_ = false;
  u8* base_ = nullptr;
  std::string folder_, server_ = EDEN_SERVER_URL, key_, name_;
  std::string profile_, registered_as_, file_;  // file_: the profile's id, which names its files
  u64 player_ = 0;
  std::deque<Score> scores_;
  std::map<u32, Read> enumerators_;
  std::deque<Read> reads_;
  Read* active_ = nullptr;
};

Online& TheOnline() {
  static Online* online = new Online;  // never destroyed: its threads run until the process ends
  return *online;
}

}  // namespace

void EdenOnlineFrame(u8* base) { TheOnline().Frame(base); }

// XUserGetSigninState: 2 is signed in to LIVE, which the game wants before it touches leaderboards.
REX_EXTERN(__imp__sub_82E7A6B8);
REX_HOOK_RAW(sub_82E7A6B8) {
  const u32 user = ctx.r3.u32;
  __imp__sub_82E7A6B8(ctx, base);
  if (user == 0 && ctx.r3.u32 != 0 && TheOnline().SignedIn()) ctx.r3.u64 = 2;
}

// XUserGetXUID: which player is the one here
REX_EXTERN(__imp__sub_82E7AFE8);
REX_HOOK_RAW(sub_82E7AFE8) {
  const u32 user = ctx.r3.u32, out = ctx.r5.u32;
  __imp__sub_82E7AFE8(ctx, base);
  if (user == 0 && ctx.r3.u32 == 0 && out) TheOnline().own_xuid = Load<u64>(base + out);
}

// The game's own result: r3 is its session (+4 the archive, 1 to 6, +8 the difficulty, 1 or 2, +12 Kinect), then the score,
// purified in percent, support items and the time. It goes on to Xbox LIVE only inside of a LIVE session, so it is taken here.
REX_EXTERN(__imp__sub_82D72AE8);
REX_HOOK_RAW(sub_82D72AE8) {
  constexpr u32 kResult[5][2][2] = {  // archive, difficulty: all time and weekly
      {{11, 12}, {22, 41}}, {{25, 44}, {26, 45}}, {{29, 48}, {30, 53}}, {{33, 52}, {34, 49}}, {{37, 56}, {38, 57}}};
  constexpr u32 kHope[2] = {62, 64};
  const u32 archive = Load<u32>(base + ctx.r3.u32 + 4), difficulty = Load<u32>(base + ctx.r3.u32 + 8);
  const bool kinect = base[ctx.r3.u32 + 12] != 0;
  const i64 score = std::clamp<i64>(ctx.r4.s32, 0, 67108863), purified = std::clamp<i64>(ctx.r5.s8, 0, 100);
  const i64 items = std::clamp<i64>(ctx.r6.s8, 0, 100), time = std::clamp<i64>(ctx.r7.s32, 1, 5999999);
  const bool counts = EdenResultCounts();
  REXLOG_INFO("online: result: archive {}, difficulty {}, score {}, purified {}, items {}, time {}{}", archive, difficulty, score,
              purified, items, time, counts ? "" : ", not sent: made with the test menu");
  if (counts && !kinect && score > 0) {
    if (archive == 6) {
      for (const u32 board : kHope) TheOnline().AddScore(board, score, "1:i:" + std::to_string(time));
    } else if (archive >= 1 && archive <= 5 && (difficulty == 1 || difficulty == 2)) {
      const std::string columns = "1:i:" + std::to_string(purified) + ",2:i:" + std::to_string(time) + ",3:i:" + std::to_string(items) +
                                  ",4:i:" + std::to_string(score);
      for (const u32 board : kResult[archive - 1][difficulty - 1]) {
        TheOnline().AddScore(board, score << 37 | purified << 30 | items << 23 | (8388607 - time), columns);
      }
    }
  }
  __imp__sub_82D72AE8(ctx, base);
}

namespace {
/** XUSER_STATS_SPEC: a board, a column count and room for 64 columns. */
std::vector<View> Specs(const u8* base, u32 count, u32 specs) {
  std::vector<View> views;
  for (u32 i = 0; i < count && i < 10 && specs; ++i) {
    const u8* spec = base + specs + i * 136;
    View& view = views.emplace_back();
    view.board = Load<u32>(spec);
    for (u32 c = 0; c < std::min<u32>(64, Load<u32>(spec + 4)); ++c) view.columns.push_back(Load<u16>(spec + 8 + c * 2));
  }
  return views;
}

// XUserCreateStatsEnumeratorByRank and ByXuid: title, rank or player, rows, spec count, specs, size, handle.
void NoteEnumerator(PPCContext& ctx, u8* base, void (*original)(PPCContext&, u8*), bool around) {
  Read read;
  read.kind = around ? Read::kAround : Read::kTop;
  read.start = around ? 1 : std::max<u32>(1, ctx.r4.u32);
  read.rows = std::min<u32>(100, ctx.r5.u32);
  const u32 handle = ctx.r9.u32;
  read.views = Specs(base, ctx.r6.u32, ctx.r7.u32);
  original(ctx, base);
  if (ctx.r3.u32 == 0 && !read.views.empty() && handle && TheOnline().SignedIn()) {
    read.handle = Load<u32>(base + handle);
    TheOnline().AddEnumerator(std::move(read));
  }
}
}  // namespace
REX_EXTERN(__imp__sub_82E7A798);
REX_HOOK_RAW(sub_82E7A798) { NoteEnumerator(ctx, base, __imp__sub_82E7A798, false); }
REX_EXTERN(__imp__sub_82E7A7F8);
REX_HOOK_RAW(sub_82E7A7F8) { NoteEnumerator(ctx, base, __imp__sub_82E7A7F8, true); }

// XUserReadStats: title, player count, players, spec count, specs, size, results, overlapped. The first call has no room and
// asks for the size.
REX_EXTERN(__imp__sub_82E7A6C0);
REX_HOOK_RAW(sub_82E7A6C0) {
  const u32 players = ctx.r5.u32, size = ctx.r8.u32, results = ctx.r9.u32, overlapped = ctx.r10.u32;
  Read read;
  read.kind = Read::kPlayers;
  read.rows = std::min<u32>(101, ctx.r4.u32);
  read.views = Specs(base, ctx.r6.u32, ctx.r7.u32);
  if (!TheOnline().SignedIn() || read.views.empty() || !players || !size) return __imp__sub_82E7A6C0(ctx, base);
  const u32 needed = Online::ResultSize(read), room = Load<u32>(base + size);
  if (!results || room < needed) {
    Store<u32>(base + size, needed);
    ctx.r3.u64 = 122;  // ERROR_INSUFFICIENT_BUFFER
    return;
  }
  if (!overlapped) return __imp__sub_82E7A6C0(ctx, base);
  for (u32 p = 0; p < read.rows; ++p) read.players.push_back(Load<u64>(base + players + p * 8));
  read.buffer = results;
  read.size = room;
  read.overlapped = overlapped;
  if (!TheOnline().AddRead(std::move(read))) return __imp__sub_82E7A6C0(ctx, base);
  ctx.r3.u64 = kPending;
}

// XEnumerate: handle, buffer, size, item count, overlapped
REX_EXTERN(__imp__sub_82E7A590);
REX_HOOK_RAW(sub_82E7A590) {
  if (TheOnline().Enumerate(ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r7.u32)) {
    ctx.r3.u64 = kPending;
    return;
  }
  __imp__sub_82E7A590(ctx, base);
}

// XCancelOverlapped
REX_EXTERN(__imp__sub_82E7B3B0);
REX_HOOK_RAW(sub_82E7B3B0) {
  if (TheOnline().Cancel(ctx.r3.u32)) {
    ctx.r3.u64 = 0;
    return;
  }
  __imp__sub_82E7B3B0(ctx, base);
}

// CloseHandle
REX_EXTERN(__imp__sub_82E7AB80);
REX_HOOK_RAW(sub_82E7AB80) {
  TheOnline().Close(ctx.r3.u32);
  __imp__sub_82E7AB80(ctx, base);
}

// XShowGamerCardUI: there are no gamer cards here
REX_HOOK_RAW(sub_82E7AF00) { ctx.r3.u64 = kFailed; }
