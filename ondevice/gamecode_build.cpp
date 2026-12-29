#include "gamecode_build.h"

#include <pthread.h>

#include <atomic>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <sstream>

extern "C" const char eden_prelude[], eden_prelude_end[], eden_arguments[], eden_arguments_end[], eden_manifest[], eden_manifest_end[];

namespace eden {

namespace {

struct Hash {  // two FNV-1a, enough to tell builds and packages apart
  uint64_t a = 14695981039346656037ull, b = 0x9E3779B97F4A7C15ull;
  void Add(const char* data, size_t size) {
    for (size_t i = 0; i < size; ++i) {
      a = (a ^ static_cast<uint8_t>(data[i])) * 1099511628211ull;
      b = (b + static_cast<uint8_t>(data[i])) * 0xD6E8FEB86659FD93ull ^ (b >> 29);
    }
  }
};

bool WriteWhole(const std::filesystem::path& path, const char* data, size_t size) {
  const std::string temporary = path.string() + ".tmp";
  std::FILE* file = std::fopen(temporary.c_str(), "wb");
  if (!file) return false;
  bool good = std::fwrite(data, 1, size, file) == size;
  good = std::fclose(file) == 0 && good;
  if (good && std::rename(temporary.c_str(), path.c_str()) == 0) return true;
  std::remove(temporary.c_str());
  return false;
}

bool ReadWhole(const std::filesystem::path& path, std::vector<char>& data) {
  std::FILE* file = std::fopen(path.c_str(), "rb");
  if (!file) return false;
  std::fseek(file, 0, SEEK_END);
  const long size = std::ftell(file);
  std::rewind(file);
  data.resize(size > 0 ? static_cast<size_t>(size) : 0);
  const bool good = size > 0 && std::fread(data.data(), 1, data.size(), file) == data.size();
  std::fclose(file);
  return good;
}

}  // namespace

std::string GameCodeId(const std::string& program) {
  Hash hash;
  hash.Add(eden_prelude, static_cast<size_t>(eden_prelude_end - eden_prelude));
  hash.Add(eden_arguments, static_cast<size_t>(eden_arguments_end - eden_arguments));
  hash.Add(eden_manifest, static_cast<size_t>(eden_manifest_end - eden_manifest));
  hash.Add(program.data(), program.size());
  char text[40];
  std::snprintf(text, sizeof(text), "%016llx%08x", static_cast<unsigned long long>(hash.a), static_cast<unsigned>(hash.b >> 32));
  return text;
}

// <folder>/<id>/<name>.o, and "complete" with the names and sizes once all are there
bool LoadGameCode(const std::filesystem::path& folder, const std::string& id, std::vector<GameObject>& objects) {
  std::ifstream list(folder / id / "complete");
  std::string name;
  size_t size;
  while (list >> name >> size) {
    GameObject object{name, {}};
    if (!ReadWhole(folder / id / (name + ".o"), object.data) || object.data.size() != size) {
      objects.clear();
      return false;
    }
    objects.push_back(std::move(object));
  }
  return !objects.empty();
}

std::string BuildGameCode(const std::filesystem::path& package, const std::filesystem::path& folder, const std::string& id,
                          unsigned threads, const GameProgress& progress, const GameMusic& music) {
  std::error_code error;
  // Code of an earlier version of the app or another package is of no use any more.
  for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
    std::error_code ignored;
    if (it->path().filename() != id) std::filesystem::remove_all(it->path(), ignored);
  }
  std::filesystem::create_directories(folder / id, error);
  if (error) return "cannot create " + (folder / id).string();
  progress(0, 0);
  std::vector<GameSource> sources;
  if (std::string why = GenerateGame(package, folder / id / "work", threads, sources, music); !why.empty()) return why;

  struct Work {
    std::vector<GameSource>* sources;
    std::filesystem::path folder;
    const GameProgress* progress;
    std::atomic<size_t> next{0};
    std::mutex mutex;
    size_t done = 0;
    std::string why;
    std::vector<size_t> sizes;
  } work{&sources, folder / id, &progress};
  work.sizes.resize(sources.size());
  progress(0, sources.size());
  const auto worker = [](void* p) -> void* {
    Work& work = *static_cast<Work*>(p);
    for (size_t i; (i = work.next++) < work.sources->size();) {
      GameSource& source = (*work.sources)[i];
      const std::filesystem::path path = work.folder / (source.name + ".o");
      std::vector<char> object;
      std::string why;
      if (!ReadWhole(path, object)) {
        why = CompileGame(source, object);
        if (why.empty() && !WriteWhole(path, object.data(), object.size())) why = "cannot write " + path.string();
      }
      source.text = {};
      std::lock_guard lock(work.mutex);
      work.sizes[i] = object.size();
      if (!why.empty()) {
        if (work.why.empty()) work.why = why;
        work.next = work.sources->size();
        return nullptr;
      }
      (*work.progress)(++work.done, work.sources->size());
    }
    return nullptr;
  };
  // Clang goes deep into large functions, deeper than the usual stack of a thread.
  pthread_attr_t attributes;
  pthread_attr_init(&attributes);
  pthread_attr_setstacksize(&attributes, 16 * 1024 * 1024);
  std::vector<pthread_t> pool;
  for (unsigned i = 0; i < std::max(1u, threads); ++i) {
    pthread_t thread;
    if (pthread_create(&thread, &attributes, worker, &work) == 0) pool.push_back(thread);
  }
  pthread_attr_destroy(&attributes);
  if (pool.empty()) worker(&work);
  for (pthread_t thread : pool) pthread_join(thread, nullptr);
  if (!work.why.empty()) return work.why;
  std::string list;
  for (size_t i = 0; i < sources.size(); ++i) list += sources[i].name + " " + std::to_string(work.sizes[i]) + "\n";
  if (!WriteWhole(folder / id / "complete", list.data(), list.size())) return "cannot write to " + (folder / id).string();
  return {};
}

}  // namespace eden
