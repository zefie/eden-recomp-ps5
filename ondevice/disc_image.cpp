#include "disc_image.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <set>
#include <vector>

namespace eden {

namespace {

constexpr uint64_t kSector = 2048;
constexpr uint32_t kTitle = 0x5553084C;
constexpr uint64_t kPartitions[] = {0, 0xFB20, 0x20600, 0x2080000, 0xFD90000};  // as ReXGlue's gdfx.cpp

struct File {
  int fd;
  explicit File(const std::string& path) : fd(open(path.c_str(), O_RDONLY)) {}
  ~File() { if (fd >= 0) close(fd); }
  bool Read(uint64_t at, void* out, size_t size) const {
    return fd >= 0 && pread(fd, out, size, static_cast<off_t>(at)) == static_cast<ssize_t>(size);
  }
};

uint32_t Little(const uint8_t* p) { return p[0] | uint32_t{p[1]} << 8 | uint32_t{p[2]} << 16 | uint32_t{p[3]} << 24; }
uint32_t Big(const uint8_t* p) { return p[3] | uint32_t{p[2]} << 8 | uint32_t{p[1]} << 16 | uint32_t{p[0]} << 24; }

struct Hash {
  uint64_t a = 14695981039346656037ull;
  void Add(const uint8_t* data, size_t size) {
    for (size_t i = 0; i < size; ++i) a = (a ^ data[i]) * 1099511628211ull;
  }
};

DiscImage Check(const std::string& path) {
  DiscImage found;
  File file(path);
  struct stat info = {};
  uint8_t volume[28];
  if (file.fd < 0 || fstat(file.fd, &info) != 0) return found;
  const uint64_t* partition = std::find_if(std::begin(kPartitions), std::end(kPartitions), [&](uint64_t at) {
    return file.Read(at + 32 * kSector, volume, sizeof(volume)) && !std::memcmp(volume, "MICROSOFT*XBOX*MEDIA", 20);
  });
  if (partition == std::end(kPartitions)) return found;
  found.state = DiscImage::State::kArriving;
  found.path = path;
  found.size = static_cast<uint64_t>(info.st_size);

  struct Table {
    uint64_t at, size;
    bool root;
  };
  std::vector<Table> tables{{*partition + Little(volume + 20) * kSector, Little(volume + 24), true}};
  std::set<uint64_t> seen;
  uint64_t end = 0;
  std::vector<uint8_t> program(64 << 10), table;
  uint64_t program_at = 0;
  while (!tables.empty()) {
    const Table next = tables.back();
    tables.pop_back();
    if (next.size == 0 || !seen.insert(next.at).second) continue;
    if (next.size > (32u << 20)) return {};
    end = std::max(end, next.at + next.size);
    table.resize(next.size);
    if (!file.Read(next.at, table.data(), table.size())) return found;  // not that far yet
    // A tree in the original; its entries follow each other, with 0xFF up to the end of a sector.
    for (size_t at = 0; at + 14 <= table.size();) {
      const uint8_t* const e = table.data() + at;
      if (e[0] == 0xFF && e[1] == 0xFF) {
        at = (at / kSector + 1) * kSector;
        continue;
      }
      const size_t name = e[13];
      if (name == 0 || at + 14 + name > table.size()) break;
      const uint64_t data = *partition + Little(e + 4) * kSector, size = Little(e + 8);
      if (e[12] & 0x10) tables.push_back({data, size, false});
      else end = std::max(end, data + size);
      if (next.root && name == 11 && !strncasecmp(reinterpret_cast<const char*>(e + 14), "default.xex", 11)) program_at = data;
      at = (at + 14 + name + 3) & ~size_t{3};
    }
  }
  if (!program_at) {
    found.state = DiscImage::State::kWrong;
    return found;
  }
  if (!file.Read(program_at, program.data(), program.size())) return found;
  uint32_t title = 0;
  if (!std::memcmp(program.data(), "XEX2", 4)) {
    for (uint32_t i = 0; i < std::min(Big(program.data() + 20), 256u); ++i) {
      const uint32_t value = Big(program.data() + 28 + i * 8);
      if (Big(program.data() + 24 + i * 8) == 0x40006 && value + 16 <= program.size()) title = Big(program.data() + value + 12);
    }
  }
  if (title != kTitle) {
    found.state = DiscImage::State::kWrong;
    return found;
  }
  found.whole = end;
  if (found.size < end) return found;
  // The program's header has the hashes that cover the rest of it.
  Hash hash;
  hash.Add(program.data(), program.size());
  char text[24];
  std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(hash.a));
  found.id = text;
  found.state = DiscImage::State::kReady;
  return found;
}

}  // namespace

DiscImage LookForDisc(const std::string& folder) {
  const auto rank = [](const DiscImage& d) { return d.state == DiscImage::State::kReady ? 4 : d.whole ? 3 : d.state == DiscImage::State::kArriving ? 2 : d.state == DiscImage::State::kWrong ? 1 : 0; };
  DiscImage best;
  std::error_code error;
  for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
    std::error_code ignored;
    if (!it->is_regular_file(ignored)) continue;
    DiscImage found = Check(it->path().string());
    if (rank(found) > rank(best)) best = std::move(found);
  }
  return best;
}

}  // namespace eden
