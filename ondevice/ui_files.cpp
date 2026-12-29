#include "ui_files.h"

#include <fcntl.h>
#include <strings.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string_view>
#include <vector>

// Made by art/ps_ui.py
__asm__(".section .rodata\n.balign 16\n.globl eden_ui\n.hidden eden_ui\neden_ui:\n.incbin \"" EDEN_UI "\"\n.previous\n");
extern "C" const uint8_t eden_ui[];

namespace eden {

namespace {

using Bytes = std::vector<uint8_t>;

uint32_t Little(const uint8_t* p) { return p[0] | uint32_t{p[1]} << 8 | uint32_t{p[2]} << 16 | uint32_t{p[3]} << 24; }
void PutLittle(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i)); }

/** One file of the disc, by its path in lower or upper case. */
class Disc {
 public:
  explicit Disc(const std::string& path) : path_(path) {
    if (std::filesystem::is_directory(path)) return;
    fd_ = open(path.c_str(), O_RDONLY);
    for (const uint64_t at : {uint64_t{0}, uint64_t{0xFB20}, uint64_t{0x20600}, uint64_t{0x2080000}, uint64_t{0xFD90000}}) {  // as disc_image.cpp
      uint8_t volume[28];
      if (Read(at + 32 * kSector, volume, sizeof(volume)) && !std::memcmp(volume, "MICROSOFT*XBOX*MEDIA", 20)) {
        partition_ = at;
        root_ = {Little(volume + 20), Little(volume + 24)};
        return;
      }
    }
  }
  ~Disc() { if (fd_ >= 0) close(fd_); }

  std::optional<Bytes> Get(const std::string& name) const {
    if (fd_ < 0) {
      std::ifstream file(path_ + "/" + name, std::ios::binary);
      if (!file) return std::nullopt;
      return Bytes(std::istreambuf_iterator<char>(file), {});
    }
    Place at = root_;
    for (size_t from = 0; from <= name.size();) {
      const size_t to = std::min(name.find('/', from), name.size());
      if (!Find(at, std::string_view(name).substr(from, to - from))) return std::nullopt;
      from = to + 1;
    }
    if (at.size > (32u << 20)) return std::nullopt;
    Bytes data(at.size);
    if (!Read(partition_ + uint64_t{at.sector} * kSector, data.data(), data.size())) return std::nullopt;
    return data;
  }

 private:
  static constexpr uint64_t kSector = 2048;
  struct Place { uint32_t sector = 0, size = 0; };

  bool Read(uint64_t at, void* out, size_t size) const {
    return fd_ >= 0 && pread(fd_, out, size, static_cast<off_t>(at)) == static_cast<ssize_t>(size);
  }
  bool Find(Place& at, std::string_view name) const {
    if (at.size == 0 || at.size > (32u << 20)) return false;
    Bytes table(at.size);
    if (!Read(partition_ + uint64_t{at.sector} * kSector, table.data(), table.size())) return false;
    for (size_t i = 0; i + 14 <= table.size();) {
      const uint8_t* const e = table.data() + i;
      if (e[0] == 0xFF && e[1] == 0xFF) {
        i = (i / kSector + 1) * kSector;
        continue;
      }
      const size_t length = e[13];
      if (length == 0 || i + 14 + length > table.size()) break;
      if (length == name.size() && !strncasecmp(reinterpret_cast<const char*>(e + 14), name.data(), length)) {
        at = {Little(e + 4), Little(e + 8)};
        return true;
      }
      i = (i + 14 + length + 3) & ~size_t{3};
    }
    return false;
  }

  std::string path_;
  int fd_ = -1;
  uint64_t partition_ = 0;
  Place root_;
};

struct Picture {
  uint32_t width, height, mips, format;
  const uint8_t* data;
  size_t size;
};

std::optional<Picture> Find(std::string_view name) {
  const uint32_t count = Little(eden_ui);
  const uint8_t* data = eden_ui + 4 + count * 52;
  for (uint32_t i = 0; i < count; ++i) {
    const uint8_t* const e = eden_ui + 4 + i * 52;
    const size_t size = Little(e + 48);
    if (name == reinterpret_cast<const char*>(e)) return Picture{Little(e + 32), Little(e + 36), Little(e + 40), Little(e + 44), data, size};
    data += size;
  }
  return std::nullopt;
}

/** Puts a picture in the place of a texture, a whole DDS file, inside of other data. Same format and sizes only. */
bool Replace(Bytes& file, size_t at, const Picture& with) {
  if (at + 128 + with.size > file.size() || std::memcmp(&file[at], "DDS ", 4)) return false;
  if (Little(&file[at + 12]) != with.height || Little(&file[at + 16]) != with.width || Little(&file[at + 28]) != with.mips) return false;
  if (std::memcmp(&file[at + 84], with.format == 3 ? "DXT3" : "DXT5", 4)) return false;
  std::memcpy(&file[at + 128], with.data, with.size);
  return true;
}

// ---- the texts: UTF-16, records of a group, a key and a text; a text may have several lines
using Text = std::u16string;
using View = std::u16string_view;

enum Sign : char16_t { kA = 0x2A8, kB, kX, kY, kLB, kRB, kLT, kRT, kLeftRight = 0x2B5, kBack = 0x2B6, kStart, kRightPress, kPad, kRightTurn };
bool IsSign(char16_t c) { return c >= 0x2A8 && c <= 0x2BF; }

void ReplaceAll(Text& text, View what, View with) {
  for (size_t at = 0; (at = text.find(what, at)) != Text::npos; at += with.size()) text.replace(at, what.size(), with);
}

/** Where the word is not part of a longer one. */
void ReplaceWord(Text& text, View what, View with) {
  const auto letter = [](char16_t c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; };
  for (size_t at = 0; (at = text.find(what, at)) != Text::npos;) {
    const size_t end = at + what.size();
    if ((at && letter(text[at - 1])) || (end < text.size() && letter(text[end]))) {
      at = end;
    } else {
      text.replace(at, what.size(), with);
      at += with.size();
    }
  }
}

/** Leaves out the hints that begin with one of the signs, each up to the next sign. */
void DropHints(Text& text, View signs) {
  Text kept;
  for (size_t at = 0; at < text.size();) {
    size_t end = at;
    while (end < text.size() && IsSign(text[end])) ++end;
    while (end < text.size() && !IsSign(text[end])) ++end;
    if (signs.find(text[at]) == View::npos) kept.append(text, at, end - at);
    at = end;
  }
  while (!kept.empty() && (kept.back() == ' ' || kept.back() == 0x3000)) kept.pop_back();
  text = kept.empty() ? Text(u" ") : kept;
}

struct Record {
  Text group, key, before;  // before: what stands between the start of the line and the text
  Text text;
};

void Change(Record& r) {
  const auto is = [&](View group, std::initializer_list<View> keys) {
    return r.group == group && (keys.size() == 0 || std::find(keys.begin(), keys.end(), View(r.key)) != keys.end());
  };
  if (r.group == u"Credit") return;
  if (is(u"KeyGuide", {})) DropHints(r.text, Text{kRightPress, kBack, kPad});
  if (is(u"KeyGuide", {u"n19"})) DropHints(r.text, Text{kA});  // the leaderboards: there are no gamer cards
  // Lumi's Garden: no switch to Kinect, nothing about its tuner or about clapping
  if (is(u"Stagezero", {u"n13"})) r.text = u" ";
  if (is(u"Stagezero", {u"n18"})) r.text.resize(std::min(r.text.find('\n'), r.text.size()));
  if (is(u"Stagezero", {u"n20", u"n21"})) {
    if (const size_t kinect = r.text.find(u"Kinect"); kinect != Text::npos) {
      const size_t line = r.text.rfind('\n', kinect);
      r.text.resize(line == Text::npos ? 0 : line);
    }
    r.text.insert(0, Text{kA, u' '});  // which button: its label is no longer right above
  }
  // "Normal (Controller)": there is no other way to play
  if (is(u"ArchiveSelect", {u"n13", u"n14", u"n15", u"n25"}) || is(u"Leaderboard", {u"n11", u"n13"})) {
    if (const size_t at = r.text.find(u" ("); at != Text::npos) r.text.resize(at);
  }
  // "(This feature is only available when using the Controller.)", with the full stop that may follow it kept
  if (is(u"ClapSe", {u"n15", u"n16"}) || is(u"SoundEffectSetting", {u"n14", u"n15"})) {
    const size_t at = r.text.find(u'('), end = r.text.find_last_of(u")\uFF09");
    if (at != Text::npos && end != Text::npos && end > at) {
      r.text.erase(at, end + 1 - at);
      size_t blank = at;
      while (blank && r.text[blank - 1] == u' ') --blank;
      r.text.erase(blank, at - blank);
    }
  }
  if (is(u"Leaderboard", {u"n64", u"n65"})) {  // the same in the middle of a sentence
    const size_t at = r.text.find(u" ("), end = r.text.find(u')');
    if (at != Text::npos && end != Text::npos && end > at) r.text.erase(at, end + 1 - at);
  }
  if (is(u"Leaderboard", {u"n54"})) r.text = u" ";
  if (is(u"Title", {u"n2"})) ReplaceAll(r.text, u"START", u"OPTIONS");
  if (is(u"ControlSetting", {u"n28", u"n29", u"n30", u"n31", u"n36", u"n37", u"n38", u"n39"})) {
    ReplaceWord(r.text, u"A", Text{kA});
    ReplaceWord(r.text, u"B", Text{kB});
    ReplaceWord(r.text, u"X", Text{kX});
    ReplaceWord(r.text, u"Y", Text{kY});
  }
  // What a player without Kinect can still see of Xbox: its online service, its storage devices, its profiles.
  if (r.group == u"Leaderboard" || r.group == u"MesNetwork" || r.group == u"SaveLoad" || r.group == u"SignInOut" || r.group == u"AdvertiseAttention") {
    for (const auto& [what, with] : {std::pair<View, View>
             {u"to Xbox LIVE", u"to the leaderboard server"}, {u"from Xbox LIVE", u"from the leaderboard server"},
             {u"au menu Xbox LIVE", u"au menu principal"}, {u"au Xbox LIVE", u"au serveur des classements"},
             {u"du Xbox Live", u"du serveur des classements"},
             {u"mit Xbox LIVE", u"mit dem Bestenlisten-Server"}, {u"zu Xbox LIVE", u"zum Bestenlisten-Server"},
             {u"connesso da Xbox LIVE", u"connesso dal server delle classifiche"}, {u"connesso a Xbox LIVE", u"connesso al server delle classifiche"},
             {u"conectado a Xbox LIVE", u"conectado al servidor de marcadores"}, {u"desconectado de Xbox LIVE", u"desconectado del servidor de marcadores"},
             {u"Xbox LIVE", u"ランキングサーバー"},
             {u"Xbox 360 Memory Unit already contains", u"The console already contains"}, {u"Xbox 360 Hard Disk already contains", u"The console already contains"},
             {u"La carte mémoire Xbox 360", u"La console"}, {u"Le disque dur Xbox 360", u"La console"},
             {u"Auf der Xbox 360 Memory Unit", u"Auf der Konsole"}, {u"Auf der Xbox 360 Festplatte", u"Auf der Konsole"},
             {u"La Memory Unit Xbox 360", u"La console"}, {u"Il disco rigido Xbox 360", u"La console"},
             {u"unidad de memoria Xbox 360", u"consola"}, {u"en el disco\nduro Xbox 360", u"en la\nconsola"},
             {u"Xbox 360 メモリーユニット", u"本体"}, {u"Xbox 360 ハードディスク", u"本体"}, {u"Xbox 360 本体", u"本体"},
             {u" gamer\nprofile", u"\nprofile"}, {u"gamer profile", u"profile"}, {u"ゲーマー プロフィール", u"プロフィール"}}) {
      ReplaceAll(r.text, what, with);
    }
  }
  ReplaceWord(r.text, u"LT", u"L2");
  ReplaceWord(r.text, u"RT", u"R2");
  ReplaceWord(r.text, u"LB", u"L1");
  ReplaceWord(r.text, u"RB", u"R1");
  for (const auto& [what, with] : {std::pair<View, View>{u"Xbox 360 Controller", u"Controller"}, {u"controller Xbox 360", u"controller"},
                                   {u"Controller Xbox 360", u"Controller"}, {u"Manette Xbox 360", u"Manette"}, {u"manette Xbox 360", u"manette"},
                                   {u"mando Xbox 360", u"mando"}, {u"Mando de Xbox 360", u"Mando"}, {u"Xbox 360 コントローラー", u"コントローラー"}}) {
    ReplaceAll(r.text, what, with);
  }
}

/**
 * Puts the makers of this version into the credits, before the thanks of the development team: lines n587 to n589. The number
 * of lines is fixed and the last ones stay on the screen, so the room comes from double blank lines ("space!!") nearby, which
 * become single ones. CreditSizes below goes with it.
 */
void AddCredits(std::vector<Record>& records) {
  constexpr int kFirst = 570, kLast = 605;
  Record* lines[kLast - kFirst + 1] = {};
  for (Record& r : records) {
    if (r.group != u"Credit" || r.key.size() != 4) continue;
    const int number = (r.key[1] - u'0') * 100 + (r.key[2] - u'0') * 10 + r.key[3] - u'0';
    if (number >= kFirst && number <= kLast) lines[number - kFirst] = &r;
  }
  std::vector<Text> old;
  for (const Record* line : lines) {
    if (!line) return;
    old.push_back(line->text);
  }
  const auto was = [&](int number) -> const Text& { return old[number - kFirst]; };
  const Text blank = was(570);
  if (!blank.starts_with(u"space!!")) return;
  for (const int number : {579, 580, 588, 589, 598, 600, 601}) {
    if (was(number) != blank) return;
  }
  std::vector<Text> now;
  const auto keep = [&](int from, int to) {
    for (int number = from; number <= to; ++number) now.push_back(was(number));
    now.push_back(blank);
  };
  const Text end = blank.substr(7);
  keep(571, 578);
  keep(581, 587);
  for (const View text : {u"PlayStation 5 Version", u"zefie", u"Claude (Anthropic)"}) now.push_back(Text(text) + end);
  now.push_back(blank);
  keep(590, 597);
  keep(599, 599);
  keep(602, 605);
  now.pop_back();
  if (now.size() != old.size()) return;
  for (size_t i = 0; i < now.size(); ++i) lines[i]->text = now[i];
}

/** The credits' script gives text sizes by line number; these are the lines that AddCredits moved. */
bool CreditSizes(Bytes& file) {
  std::string text(file.begin(), file.end());
  for (const auto& [what, with] : {std::pair<std::string_view, std::string_view>{"{173,570, 581,605,", "{173,569, 579,605,"}, {" 571,578,", " 570,577,"}}) {
    const size_t at = text.find(what);
    if (at == std::string::npos) return false;
    text.replace(at, what.size(), with);
  }
  file.assign(text.begin(), text.end());
  return true;
}

bool ChangeTexts(Bytes& file) {
  if (file.size() < 4 || file.size() % 2 || file[0] != 0xFF || file[1] != 0xFE) return false;
  Text all(file.size() / 2 - 1, 0);
  for (size_t i = 0; i < all.size(); ++i) all[i] = static_cast<char16_t>(file[2 + i * 2] | file[3 + i * 2] << 8);

  std::vector<Record> records;
  Text group;
  for (size_t at = 0; at < all.size();) {
    const size_t end = std::min(all.find('\n', at), all.size());
    const View line = View(all).substr(at, end - at);
    // "group TAB key TAB text" for the first of a group, "TAB TAB key TAB text" for the others
    const size_t name = line.starts_with(u"\t\t") ? 2 : line.find('\t') + 1;
    const size_t tab = name ? line.find('\t', name) : View::npos;
    if (tab != View::npos && tab > name) {
      if (name != 2 || line[0] != '\t') group = line.substr(0, name - 1);
      records.push_back({group, Text(line.substr(name, tab - name)), Text(line.substr(0, tab + 1)), Text(line.substr(tab + 1))});
    } else if (!records.empty()) {
      records.back().text += u'\n';
      records.back().text += line;
    } else {
      return false;
    }
    at = end + 1;
  }
  const bool ends = !all.empty() && all.back() == '\n';

  // Each text has a line with one tab after it; that is not part of it.
  const auto change = [](Record& r) {
    const size_t cut = r.text.ends_with(u"\n\t") ? r.text.size() - 2 : r.text.size();
    const Text rest = r.text.substr(cut);
    r.text.resize(cut);
    Change(r);
    r.text += rest;
  };
  for (Record& r : records) change(r);
  AddCredits(records);
  // On the picture of the controller for Lumi's Garden, the labels on the right stand in the order Y X B A. With the signs of
  // a PlayStation it is triangle, circle, cross, square, so that no line crosses a button.
  Record* labels[3] = {};
  for (Record& r : records) {
    if (r.group != u"Stagezero") continue;
    if (r.key == u"n15") labels[0] = &r;
    if (r.key == u"n16") labels[1] = &r;
    if (r.key == u"n17") labels[2] = &r;
  }
  if (labels[0] && labels[1] && labels[2]) {
    std::swap(labels[0]->text, labels[1]->text);
    std::swap(labels[1]->text, labels[2]->text);
  }

  // The leaderboards' column "Gamertag": the game has a word for the player in each language.
  Record *tag = nullptr, *player = nullptr;
  for (Record& r : records) {
    if (r.group == u"Leaderboard" && r.key == u"n34") tag = &r;
    if (r.group == u"Leaderboard" && r.key == u"n49") player = &r;
  }
  if (tag && player && tag->text.starts_with(u"Gamertag")) tag->text = player->text;

  Text out;
  for (const Record& r : records) out += r.before + r.text + u'\n';
  if (!ends) out.pop_back();
  file.resize(2 + out.size() * 2);
  for (size_t i = 0; i < out.size(); ++i) {
    file[2 + i * 2] = static_cast<uint8_t>(out[i]);
    file[3 + i * 2] = static_cast<uint8_t>(out[i] >> 8);
  }
  return true;
}

bool Same(const std::string& path, const Bytes& data) {
  std::error_code error;
  if (std::filesystem::file_size(path, error) != data.size() || error) return false;
  std::ifstream file(path, std::ios::binary);
  return file && std::equal(std::istreambuf_iterator<char>(file), {}, data.begin(), data.end(), [](char a, uint8_t b) { return static_cast<uint8_t>(a) == b; });
}

}  // namespace

std::string MakeUiFiles(const std::string& disc_path, const std::string& out) {
  const Disc disc(disc_path);
  std::string why;
  const auto make = [&](const std::string& name, auto&& change) {
    std::optional<Bytes> data = disc.Get(name);
    if (!data || !change(*data)) {
      why += (why.empty() ? "" : ", ") + name;
      return;
    }
    const std::string path = out + "/" + name;
    if (Same(path, *data)) return;
    std::error_code error;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), error);
    // A half written file must not stay under the real name.
    std::ofstream file(path + ".part", std::ios::binary);
    file.write(reinterpret_cast<const char*>(data->data()), static_cast<std::streamsize>(data->size()));
    file.close();
    if (!file) error = std::make_error_code(std::errc::io_error);
    else std::filesystem::rename(path + ".part", path, error);
    if (error) why += (why.empty() ? "" : ", ") + name;
  };
  for (const char* language : {"en", "fr", "ge", "it", "jp", "sp"}) make(std::string("common/font/Sheet1.") + language + ".txt_", ChangeTexts);
  make("common/menu/script/credit.lua", CreditSizes);
  make("common/font/fontdata/sign/sign.dds", [](Bytes& file) {
    const auto picture = Find("sign");  // larger than the original: places in it are given as fractions
    if (!picture || file.size() < 128 || std::memcmp(&file[84], "DXT3", 4)) return false;
    file.resize(128);
    PutLittle(&file[12], picture->height);
    PutLittle(&file[16], picture->width);
    PutLittle(&file[20], picture->width * picture->height);
    PutLittle(&file[28], picture->mips);
    file.insert(file.end(), picture->data, picture->data + picture->size);
    return true;
  });
  const auto inside = [&](const std::string& name, std::initializer_list<const char*> textures) {
    make(name, [&](Bytes& file) {
      return std::all_of(textures.begin(), textures.end(), [&](const char* texture) {
        const auto picture = Find(texture);
        const std::string label = std::string(texture) + ".";  // the disc has one with two dots before dds
        // A name of 32 bytes, then the texture. The name may stand elsewhere too.
        for (auto at = file.begin(); picture; ++at) {
          at = std::search(at, file.end(), label.begin(), label.end());
          if (at == file.end()) break;
          if (Replace(file, static_cast<size_t>(at - file.begin()) + 32, *picture)) return true;
        }
        return false;
      });
    });
  };
  inside("common/menu/csa/controller01_360.csa", {"pad_360"});
  inside("common/menu/csa/gui_chg_icon_pad.csa", {"gui_icon_360"});
  inside("common/menu/csa/option_viberation_01.csa", {"viberation_pad_01"});
  inside("common/menu/csa/category_icon01_new.csa", {"ic_controller_01", "ic_controller_02", "ic_vibration_01", "ic_vibration_02"});
  make("stage/zero/common/texture/help_01.dds", [](Bytes& file) {
    const auto picture = Find("help_01");
    return picture && Replace(file, 0, *picture);
  });
  return why.empty() ? why : "not changed: " + why;
}

}  // namespace eden
