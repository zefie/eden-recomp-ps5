#include "gamecode_link.h"

#include <elf.h>

#include <algorithm>
#include <climits>
#include <cstring>
#include <unordered_map>

#ifndef R_X86_64_GOTPCRELX
#define R_X86_64_GOTPCRELX 41
#define R_X86_64_REX_GOTPCRELX 42
#endif

namespace eden {

namespace {

constexpr size_t kNone = SIZE_MAX;
constexpr unsigned kGuestCode = 0;  // "rexguest": the engine asks where recompiled code begins and ends

struct Object {
  const GameObject* input;
  std::span<const Elf64_Shdr> sections;
  std::span<const Elf64_Sym> symbols;
  std::string_view strings;
  std::vector<size_t> offsets;  // of each section in the image
};

struct Definition {
  uint8_t* address;
  bool weak;
};

struct Linker {
  std::vector<Object> objects;
  std::string error;
  size_t size = 0;
  GameImage* image;
  std::unordered_map<std::string_view, Definition> definitions;
  std::unordered_map<std::string_view, void*> exports;
  uint8_t *guest_begin = nullptr, *guest_end = nullptr;
  uint8_t *slots = nullptr, *slots_end = nullptr;
  std::unordered_map<uint64_t, uint8_t*> got, thunks;

  bool Fail(std::string text) {
    if (error.empty()) error = std::move(text);
    return false;
  }

  template <typename T>
  bool View(const GameObject& o, uint64_t offset, uint64_t bytes, std::span<const T>& out) {
    if (offset > o.data.size() || bytes > o.data.size() - offset || offset % alignof(T) || bytes % sizeof(T)) {
      return Fail(o.name + ": damaged object");
    }
    out = {reinterpret_cast<const T*>(o.data.data() + offset), static_cast<size_t>(bytes / sizeof(T))};
    return true;
  }

  std::string_view Text(std::string_view table, uint32_t offset) {
    if (offset >= table.size()) return {};
    const auto end = table.find('\0', offset);
    return end == table.npos ? std::string_view{} : table.substr(offset, end - offset);
  }

  bool Parse(const GameObject& input) {
    Object o{&input, {}, {}, {}, {}};
    std::span<const Elf64_Ehdr> header;
    if (reinterpret_cast<uintptr_t>(input.data.data()) % 8 || !View(input, 0, sizeof(Elf64_Ehdr), header)) {
      return Fail(input.name + ": damaged object");
    }
    const Elf64_Ehdr& h = header[0];
    if (std::memcmp(h.e_ident, ELFMAG, SELFMAG) || h.e_ident[EI_CLASS] != ELFCLASS64 || h.e_type != ET_REL ||
        h.e_machine != EM_X86_64 || h.e_shentsize != sizeof(Elf64_Shdr)) {
      return Fail(input.name + ": not an x86-64 object");
    }
    size_t count = h.e_shnum;
    if (count == 0) {
      std::span<const Elf64_Shdr> first;
      if (!View(input, h.e_shoff, sizeof(Elf64_Shdr), first)) return false;
      count = first[0].sh_size;
    }
    if (count > input.data.size() / sizeof(Elf64_Shdr) || !View(input, h.e_shoff, count * sizeof(Elf64_Shdr), o.sections)) return Fail(input.name + ": damaged object");
    for (const Elf64_Shdr& s : o.sections) {
      std::span<const char> unused;
      if (s.sh_type != SHT_NOBITS && s.sh_type != SHT_NULL && !View(input, s.sh_offset, s.sh_size, unused)) return false;
      if (s.sh_flags & SHF_TLS) return Fail(input.name + ": thread local data");
      if (s.sh_type == SHT_INIT_ARRAY) return Fail(input.name + ": start functions");
      if (s.sh_type != SHT_SYMTAB) continue;
      std::span<const char> strings;
      if (s.sh_link >= count || !View(input, s.sh_offset, s.sh_size, o.symbols) ||
          !View(input, o.sections[s.sh_link].sh_offset, o.sections[s.sh_link].sh_size, strings)) {
        return Fail(input.name + ": damaged object");
      }
      o.strings = {strings.data(), strings.size()};
    }
    for (const Elf64_Sym& s : o.symbols) {
      if (s.st_shndx == SHN_COMMON || s.st_shndx == SHN_XINDEX || (s.st_shndx < SHN_LORESERVE && s.st_shndx >= count)) {
        return Fail(input.name + ": unsupported symbol");
      }
    }
    o.offsets.assign(count, kNone);
    objects.push_back(std::move(o));
    return true;
  }

  std::string_view SectionName(const Object& o, const Elf64_Shdr& s) {
    const auto& h = *reinterpret_cast<const Elf64_Ehdr*>(o.input->data.data());
    if (h.e_shstrndx >= o.sections.size()) return {};
    const Elf64_Shdr& names = o.sections[h.e_shstrndx];
    return Text({o.input->data.data() + names.sh_offset, static_cast<size_t>(names.sh_size)}, s.sh_name);
  }

  // recompiled code, other code, unwind tables, constants, data, zeroes
  unsigned Kind(const Object& o, const Elf64_Shdr& s) {
    if (!(s.sh_flags & SHF_ALLOC)) return 9;
    if (s.sh_flags & SHF_EXECINSTR) return SectionName(o, s) == "rexguest" ? kGuestCode : 1;
    if (SectionName(o, s) == ".eh_frame") return 2;
    if (s.sh_type == SHT_NOBITS) return 5;
    return s.sh_flags & SHF_WRITE ? 4 : 3;
  }

  size_t guest_size = 0, code_size = 0, unwind_at = 0;

  bool Place() {
    for (unsigned kind = 0; kind < 6; ++kind) {
      size = (size + 63) & ~size_t{63};
      if (kind == 2) unwind_at = size;
      for (Object& o : objects) {
        for (size_t i = 0; i < o.sections.size(); ++i) {
          const Elf64_Shdr& s = o.sections[i];
          if (Kind(o, s) != kind) continue;
          const size_t align = std::max<size_t>(1, s.sh_addralign);
          if (align > 4096 || (align & (align - 1)) || s.sh_size > (size_t{1} << 30)) return Fail(o.input->name + ": bad section");
          size = (size + align - 1) & ~(align - 1);
          o.offsets[i] = size;
          size += s.sh_size;
          if (size > (size_t{1} << 30)) return Fail("the game code is too large");
        }
      }
      if (kind == 0) guest_size = size;
      if (kind == 1) code_size = size;
      if (kind == 2) size += 4;  // the zero that ends the unwind tables
    }
    return true;
  }

  uint8_t* AddressOf(const Object& o, const Elf64_Sym& s) {
    if (s.st_shndx == SHN_ABS) return reinterpret_cast<uint8_t*>(s.st_value);
    return o.offsets[s.st_shndx] == kNone ? nullptr : image->base + o.offsets[s.st_shndx] + s.st_value;
  }

  bool Resolve(const Object& o, const Elf64_Sym& s, uint8_t*& address) {
    const unsigned bind = ELF64_ST_BIND(s.st_info);
    if (bind == STB_LOCAL) {
      address = s.st_shndx == SHN_UNDEF ? nullptr : AddressOf(o, s);
      return true;
    }
    const std::string_view name = Text(o.strings, s.st_name);
    if (name == "__start_rexguest" || name == "__stop_rexguest") {
      address = name[2] == 's' && name[4] == 'a' ? guest_begin : guest_end;
      return true;
    }
    if (name == "__dso_handle") {  // always near: each loaded module has its own
      address = image->base;
      return true;
    }
    const auto own = definitions.find(name);
    if (own != definitions.end() && !own->second.weak) {
      address = own->second.address;
      return true;
    }
    if (const auto e = exports.find(name); e != exports.end()) {
      address = static_cast<uint8_t*>(e->second);
      return true;
    }
    if (own != definitions.end()) {
      address = own->second.address;
      return true;
    }
    address = nullptr;
    return bind == STB_WEAK || Fail("the game code needs " + std::string(name));
  }

  uint8_t* Slot(std::unordered_map<uint64_t, uint8_t*>& known, uint64_t target, bool jump) {
    uint8_t*& slot = known[target];
    if (slot) return slot;
    if (slots + 16 > slots_end) return nullptr;
    slot = slots;
    slots += 16;
    if (jump) {
      constexpr uint8_t kJump[6] = {0xFF, 0x25, 0, 0, 0, 0};  // jmp *(%rip)
      std::memcpy(slot, kJump, 6);
      std::memcpy(slot + 6, &target, 8);
    } else {
      std::memcpy(slot, &target, 8);
    }
    return slot;
  }

  bool Relocate(Object& o) {
    for (const Elf64_Shdr& r : o.sections) {
      if (r.sh_type == SHT_REL) return Fail(o.input->name + ": unsupported relocation");
      if (r.sh_type != SHT_RELA || r.sh_info >= o.sections.size() || o.offsets[r.sh_info] == kNone) continue;
      std::span<const Elf64_Rela> entries;
      if (!View(*o.input, r.sh_offset, r.sh_size, entries)) return false;
      uint8_t* const section = image->base + o.offsets[r.sh_info];
      const uint64_t section_size = o.sections[r.sh_info].sh_size;
      for (const Elf64_Rela& e : entries) {
        const uint32_t type = ELF64_R_TYPE(e.r_info);
        const size_t width = type == R_X86_64_64 || type == R_X86_64_PC64 ? 8 : 4;
        if (ELF64_R_SYM(e.r_info) >= o.symbols.size() || e.r_offset > section_size || width > section_size - e.r_offset) {
          return Fail(o.input->name + ": damaged relocation");
        }
        uint8_t* target;
        if (!Resolve(o, o.symbols[ELF64_R_SYM(e.r_info)], target)) return false;
        uint8_t* const at = section + e.r_offset;
        const auto from = reinterpret_cast<int64_t>(at);
        int64_t value = reinterpret_cast<int64_t>(target) + e.r_addend;
        switch (type) {
          case R_X86_64_NONE: continue;
          case R_X86_64_64: std::memcpy(at, &value, 8); continue;
          case R_X86_64_PC64:
            value -= from;
            std::memcpy(at, &value, 8);
            continue;
          case R_X86_64_PC32: value -= from; break;
          case R_X86_64_PLT32:
            value -= from;
            if (value < INT32_MIN || value > INT32_MAX) {
              uint8_t* const jump = Slot(thunks, reinterpret_cast<uint64_t>(target), true);
              if (!jump) return Fail("too many far calls");
              value = reinterpret_cast<int64_t>(jump) + e.r_addend - from;
            }
            break;
          case R_X86_64_GOTPCREL:
          case R_X86_64_GOTPCRELX:
          case R_X86_64_REX_GOTPCRELX: {
            // A call through the table becomes a direct one when it reaches: there are tens of thousands.
            const int64_t direct = value - from;
            if (type == R_X86_64_GOTPCRELX && e.r_addend == -4 && e.r_offset >= 2 && at[-2] == 0xFF && at[-1] == 0x15 &&
                target && direct >= INT32_MIN && direct <= INT32_MAX) {
              at[-2] = 0x67;  // addr32 call
              at[-1] = 0xE8;
              value = direct;
              break;
            }
            if (type == R_X86_64_REX_GOTPCRELX && e.r_addend == -4 && e.r_offset >= 3 && at[-2] == 0x8B && target &&
                direct >= INT32_MIN && direct <= INT32_MAX) {
              at[-2] = 0x8D;  // mov from the table to lea
              value = direct;
              break;
            }
            uint8_t* const slot = Slot(got, reinterpret_cast<uint64_t>(target), false);
            if (!slot) return Fail("too many far symbols");
            value = reinterpret_cast<int64_t>(slot) + e.r_addend - from;
            break;
          }
          default: return Fail(o.input->name + ": relocation type " + std::to_string(type));
        }
        if (value < INT32_MIN || value > INT32_MAX) {
          return Fail(o.input->name + ": out of reach: " + std::string(Text(o.strings, o.symbols[ELF64_R_SYM(e.r_info)].st_name)));
        }
        const auto narrow = static_cast<int32_t>(value);
        std::memcpy(at, &narrow, 4);
      }
    }
    return true;
  }

  bool Run(std::span<const GameObject> inputs, const GameAllocate& allocate) {
    for (const GameObject& input : inputs) {
      if (!Parse(input)) return false;
    }
    if (!Place()) return false;
    std::unordered_map<std::string_view, int> names;
    for (const Object& o : objects) {
      for (const Elf64_Sym& s : o.symbols) {
        if (ELF64_ST_BIND(s.st_info) != STB_LOCAL) names[Text(o.strings, s.st_name)] = 1;
      }
    }
    const size_t slots_at = (size + 63) & ~size_t{63};
    size = slots_at + (names.size() * 2 + 64) * 16;
    image->base = allocate(size);
    if (!image->base) return Fail("no memory for the game code");
    image->size = size;
    image->code_size = code_size;
    image->unwind = image->base + unwind_at;
    std::memset(image->base, 0, size);
    guest_begin = image->base;
    guest_end = image->base + guest_size;
    slots = image->base + slots_at;
    slots_end = image->base + size;
    for (const GameExport* e = eden_exports; e != eden_exports_end; ++e) exports[e->name] = e->address;
    for (const Object& o : objects) {
      for (size_t i = 0; i < o.sections.size(); ++i) {
        const Elf64_Shdr& s = o.sections[i];
        if (o.offsets[i] != kNone && s.sh_type != SHT_NOBITS) std::memcpy(image->base + o.offsets[i], o.input->data.data() + s.sh_offset, s.sh_size);
      }
      for (const Elf64_Sym& s : o.symbols) {
        const unsigned bind = ELF64_ST_BIND(s.st_info);
        if (bind == STB_LOCAL || s.st_shndx == SHN_UNDEF) continue;
        const std::string_view name = Text(o.strings, s.st_name);
        const Definition d{AddressOf(o, s), bind == STB_WEAK};
        const auto [known, added] = definitions.emplace(name, d);
        if (added) continue;
        if (!known->second.weak && !d.weak) return Fail("two of " + std::string(name));
        if (known->second.weak && !d.weak) known->second = d;
      }
    }
    for (Object& o : objects) {
      if (!Relocate(o)) return false;
    }
    for (const GameImport* i = eden_imports; i != eden_imports_end; ++i) {
      const auto d = definitions.find(i->name);
      if (d == definitions.end()) return Fail("this game has no " + std::string(i->name) + ". Is it another version?");
      *i->slot = d->second.address;
    }
    return true;
  }
};

}  // namespace

std::string LinkGame(std::span<const GameObject> objects, const GameAllocate& allocate, GameImage& image) {
  Linker linker;
  linker.image = &image;
  linker.Run(objects, allocate);
  return linker.error;
}

}  // namespace eden
