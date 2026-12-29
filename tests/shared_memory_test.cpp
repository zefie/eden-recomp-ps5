// Checks that what shaders export stays, next to memory that the CPU writes to, with the 16 KB pages of a PS5. Build and run it
// with tests/shared-memory-test.sh. Even 4 KB parts belong to the CPU here, odd ones to the GPU.
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <random>
#include <vector>

#include <rex/memory.h>
#include "gpu/xenos/shared_memory.h"

using namespace rex;

constexpr u32 kStart = 0x100000, kParts = 64;  // 16 pages

struct Memory final : IPhysicalMemory {
  std::byte* data = static_cast<std::byte*>(mmap(nullptr, 1u << 29, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  Result<void> CopyFromPhysical(u32, std::span<std::byte>) override { std::abort(); }
  Result<void> CopyToPhysical(u32, std::span<const std::byte>) override { std::abort(); }
  Result<std::span<const std::byte>> GetReadOnlyPhysicalSpan(PhysicalRange r) override { return std::span<const std::byte>(data + r.address, r.length); }
  Result<std::span<std::byte>> GetWritablePhysicalSpan(PhysicalRange r) override { return std::span<std::byte>(data + r.address, r.length); }
  Result<void> StoreRelease32(u32, u32) override { std::abort(); }
  Result<u32> LoadAcquire32(u32) override { std::abort(); }
};
struct Watch final : IPhysicalWriteWatch {
  IPhysicalWriteListener* listener = nullptr;
  std::vector<bool> watched = std::vector<bool>(1u << 15);
  ScopeGuard AddWriteListener(IPhysicalWriteListener& l) override {
    listener = &l;
    return {};
  }
  void WatchPhysicalWrites(PhysicalRange r) override {
    for (u32 page = r.address >> 14; page <= (r.address + r.length - 1) >> 14; ++page) watched[page] = true;
  }
  ScopeGuard LockWriteWatches() override { return {}; }
};
struct Shared final : gpu::SharedMemory {
  Memory& memory;
  std::vector<std::byte> gpu = std::vector<std::byte>(kStart + kParts * 4096);
  std::function<void()> during_upload;
  Shared(Memory& m, Watch& w) : SharedMemory(m, w), memory(m) { InitializeCommon(); }
  ~Shared() override { ShutdownCommon(); }
  bool UploadRanges(const std::vector<std::pair<u32, u32>>& ranges) override {
    for (const auto& [first, count] : ranges) {
      MarkRangeValid(first << 14, count << 14, false);
      if (during_upload) during_upload();
      for (u32 page = first; page < first + count; ++page) {
        const u32 parts = TakePartsToUpload(page);
        for (u32 part = 0; part < 4; ++part) {
          const u32 at = (page << 14) + (part << 12);
          if (parts >> part & 1 && at + 4096 <= gpu.size()) std::memcpy(&gpu[at], memory.data + at, 4096);
        }
      }
    }
    return true;
  }
};

struct Run {
  Memory memory;
  Watch watch;
  Shared shared{memory, watch};
  std::vector<u8> cpu = std::vector<u8>(kParts), exported = std::vector<u8>(kParts);
  u8 value = 0;

  void CpuWrites(u32 part) {
    const u32 at = kStart + part * 4096;
    if (watch.watched[at >> 14]) {
      memory::CurrentExactWrite() = {at, 64};
      const PhysicalRange freed = shared.OnPhysicalWrite({at & ~0x3FFFu, 0x4000}, false);
      memory::CurrentExactWrite() = {};
      for (u32 page = freed.address >> 14; page <= (freed.address + freed.length - 1) >> 14; ++page) watch.watched[page] = false;
    }
    cpu[part] = ++value;
    std::memset(memory.data + at, value, 4096);
  }
  void Request() { shared.RequestRange(kStart, kParts * 4096); }
  void Exports() {  // declares it all, as the game does
    ++value;
    for (u32 part = 1; part < kParts; part += 2) std::memset(&shared.gpu[kStart + part * 4096], exported[part] = value, 4096);
    shared.RangeExportedByGPU(kStart, kParts * 4096);
  }
  u32 Faults() {
    u32 faults = 0;
    for (u32 part = 0; part < kParts; ++part) faults += static_cast<u8>(shared.gpu[kStart + part * 4096]) != (part & 1 ? exported : cpu)[part];
    return faults;
  }
};

int main() {
  int failed = 0;
  const auto report = [&](const char* name, u32 faults) {
    std::printf("%-55s %s (%u wrong parts)\n", name, faults ? "FAILED" : "ok", faults);
    failed += faults != 0;
  };
  {
    Run run;
    run.Request(), run.Exports(), run.CpuWrites(0);
    run.shared.during_upload = [&] { run.CpuWrites(0); };
    run.Request();
    run.shared.during_upload = nullptr;
    run.Exports(), run.Request();
    report("a write while its page is uploaded", run.Faults());
  }
  {
    Run run;
    run.Request(), run.Exports(), run.CpuWrites(0), run.CpuWrites(40), run.Request();
    run.CpuWrites(20);
    run.Exports(), run.Request();
    report("a write that invalidates the pages around it", run.Faults());
  }
  u32 faults = 0;
  for (u32 seed = 0; seed < 300; ++seed) {
    Run run;
    std::mt19937 random(seed);
    const auto write = [&] {
      for (u32 i = random() % 4; i; --i) run.CpuWrites(random() % (kParts / 2) * 2);
    };
    run.Request(), run.Exports();
    for (int frame = 0; frame < 40; ++frame) {
      write();
      run.shared.during_upload = random() % 3 ? std::function<void()>() : write;
      run.Request();
      run.shared.during_upload = nullptr;
      write();
      run.Exports();
      write();
      run.Request();
      faults += run.Faults();
    }
    munmap(run.memory.data, 1u << 29);
  }
  report("300 runs of 40 frames with writes at any time", faults);
  return failed != 0;
}
