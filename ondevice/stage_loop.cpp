#include "stage_loop.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>

#include <rex/filesystem/file.h>
#include <rex/filesystem/file_open.h>
#include <rex/filesystem/file_system.h>

extern "C" {
#include "libavcodec/avcodec.h"
}

namespace eden {

namespace {

// The game's files for them, and the volume that the game's settings (bgmN.cfg.xml_) give each. bgm6 is bgm5 again, and
// 7 to 9 are another arrangement, 10 dB louder: going there is a jump.
struct Version {
  std::string_view file;
  float volume;
};
constexpr float kLouder = 2;  // these six are quiet
constexpr Version kVersions[] = {{"reqBGM0.bin", .6f}, {"reqBGM1.bin", .6f}, {"reqBGM2.bin", .6f}, {"reqBGM3.bin", .45f}, {"reqBGM4.bin", .45f}, {"reqBGM5.bin", .45f}};
static_assert(std::size(kVersions) == std::tuple_size_v<StageLoops>);
constexpr size_t kPacket = 2048, kPacketHeader = 4, kFrameSamples = 512;

struct Bytes : std::vector<uint8_t> {
  using std::vector<uint8_t>::vector;
  uint32_t U32(size_t i) const { return i + 4 > size() ? 0 : uint32_t{at(i + 3)} << 24 | uint32_t{at(i + 2)} << 16 | uint32_t{at(i + 1)} << 8 | at(i); }
  uint32_t U16(size_t i) const { return i + 2 > size() ? 0 : uint32_t{at(i + 1)} << 8 | at(i); }
};

Bytes Read(rex::filesystem::IFileSystem& files, std::string_view path, uint64_t offset, size_t size) {
  auto opened = files.Open(path, {.disposition = rex::filesystem::Disposition::kOpen, .access = rex::filesystem::Access::kReadAccess});
  Bytes bytes;
  if (!opened || !opened->file) return bytes;
  bytes.resize(size);
  size_t have = 0;
  while (have < size) {
    const auto got = opened->file->Read(std::span<uint8_t>(bytes.data() + have, size - have), offset + have);
    if (!got || *got == 0) break;
    have += *got;
  }
  bytes.resize(have);
  return bytes;
}

/** Decodes every frame of a two channel XMA stream. */
std::vector<float> Decode(const Bytes& xma) {
  // Without the packet headers the frames follow each other.
  const size_t packets = xma.size() / kPacket, payload = (kPacket - kPacketHeader) * 8;
  std::vector<uint8_t> bits;
  std::vector<size_t> first;  // where the first frame that begins in a packet is
  for (size_t p = 0; p < packets; ++p) {
    const uint8_t* const at = xma.data() + p * kPacket;
    first.push_back(p * payload + ((at[0] & 3u) << 13 | uint32_t{at[1]} << 5 | at[2] >> 3));
    bits.insert(bits.end(), at + kPacketHeader, at + kPacket);
  }
  const size_t end = bits.size() * 8;
  const auto bit = [&](size_t i) { return bits[i / 8] >> (7 - i % 8) & 1u; };

  std::vector<float> samples;
  const AVCodec* const codec = avcodec_find_decoder(AV_CODEC_ID_XMAFRAMES);
  AVCodecContext* context = codec ? avcodec_alloc_context3(codec) : nullptr;
  AVPacket* packet = av_packet_alloc();
  AVFrame* frame = av_frame_alloc();
  if (context && packet && frame) {
    context->sample_rate = 44100;
    context->channels = 2;
    context->flags2 |= AV_CODEC_FLAG2_SKIP_MANUAL;
  }
  if (context && packet && frame && avcodec_open2(context, codec, nullptr) >= 0 && !first.empty()) {
    std::vector<uint8_t> data;
    for (size_t at = first[0]; at + 15 <= end;) {
      size_t length = 0;
      for (size_t i = 0; i < 15; ++i) length = length << 1 | bit(at + i);
      const size_t p = at / payload;
      bool more = false;
      if (length > 15 && length != 0x7FFF && at + length <= end) {
        const size_t size = (length + 7) / 8;
        data.assign(1 + size + AV_INPUT_BUFFER_PADDING_SIZE, 0);
        data[0] = static_cast<uint8_t>((size * 8 - length) << 2);
        for (size_t i = 0; i < length; ++i) data[1 + i / 8] |= static_cast<uint8_t>(bit(at + i) << (7 - i % 8));
        packet->data = data.data();
        packet->size = static_cast<int>(1 + size);
        const size_t old = samples.size();
        samples.resize(old + kFrameSamples * 2);
        if (avcodec_send_packet(context, packet) >= 0 && avcodec_receive_frame(context, frame) >= 0 && frame->nb_samples >= static_cast<int>(kFrameSamples)) {
          const auto* const left = reinterpret_cast<const float*>(frame->data[0]);
          const auto* const right = reinterpret_cast<const float*>(frame->data[1]);
          for (size_t i = 0; left && right && i < kFrameSamples; ++i) {
            samples[old + i * 2] = left[i];
            samples[old + i * 2 + 1] = right[i];
          }
        }
        more = bit(at + length - 1);  // another frame follows in this packet
        at += length;
      }
      if (!more) {
        if (p + 1 >= packets) break;
        at = first[p + 1];
      }
    }
  }
  if (packet) packet->data = nullptr;
  av_frame_free(&frame);
  av_packet_free(&packet);
  avcodec_free_context(&context);
  return samples;
}

/** One version, from a file with a RIFF wave of XMA2 in it. Empty when it is not as expected. */
std::vector<int16_t> ReadVersion(const Bytes& file, float volume) {
  const size_t riff = file.U32(8), size = file.U32(0xFC);
  if (file.size() < 0x400 || std::memcmp(file.data(), "SREQ", 4) != 0 || riff > file.size() || size > file.size() - riff || size < 64 ||
      std::memcmp(file.data() + riff, "RIFF", 4) != 0) {
    return {};
  }
  uint32_t rate = 0, begin = 0, length = 0;
  Bytes xma;
  for (size_t at = riff + 12; at + 8 <= riff + size;) {
    const size_t bytes = file.U32(at + 4), body = at + 8;
    if (bytes > riff + size - body) return {};
    if (!std::memcmp(file.data() + at, "fmt ", 4)) {
      if (bytes < 52 || file.U16(body) != 0x166 || file.U16(body + 2) != 2 || file.U16(body + 18) != 1) return {};
      rate = file.U32(body + 4);
      begin = file.U32(body + 40);
      length = file.U32(body + 44);
    } else if (!std::memcmp(file.data() + at, "data", 4)) {
      xma.assign(file.begin() + static_cast<std::ptrdiff_t>(body), file.begin() + static_cast<std::ptrdiff_t>(body + bytes));
    }
    at = body + bytes + (bytes & 1);
  }
  if (rate != 44100 || xma.empty()) return {};
  // 64 or 128 beats, within a few milliseconds
  size_t frames = 0;
  for (const size_t whole : {kPhraseFrames / 2, kPhraseFrames}) {
    if (std::abs(static_cast<double>(length) * 48000 / rate - static_cast<double>(whole)) < 480) frames = whole;
  }
  const std::vector<float> samples = Decode(xma);
  const size_t count = samples.size() / 2;
  if (!frames || begin == 0 || size_t{begin} + length > count + kFrameSamples) return {};
  std::vector<int16_t> out(frames * 2);
  const double step = static_cast<double>(length) / static_cast<double>(frames);
  for (size_t i = 0; i < frames; ++i) {
    const double at = static_cast<double>(i) * step + begin;
    const auto whole = static_cast<size_t>(at);
    const float t = static_cast<float>(at - static_cast<double>(whole));
    for (size_t channel = 0; channel < 2; ++channel) {
      const auto s = [&](size_t offset) { return whole + offset - 1 < count ? samples[(whole + offset - 1) * 2 + channel] : 0.f; };
      const float a = s(0), b = s(1), c = s(2), d = s(3);
      const float value = b + .5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));
      out[i * 2 + channel] = static_cast<int16_t>(std::clamp(value * volume, -1.f, 1.f) * 32767);
    }
  }
  return out;
}

}  // namespace

bool ReadStageLoops(rex::filesystem::IFileSystem& files, StageLoops& loops) {
  for (size_t i = 0; i < loops.size(); ++i) {
    loops[i] = ReadVersion(Read(files, "game:\\stage\\zero\\common\\sound\\" + std::string(kVersions[i].file), 0, 4 << 20), kVersions[i].volume * kLouder);
    if (loops[i].empty()) return false;
  }
  return true;
}

bool LoopPlayer::Fill(int16_t* out, size_t frames) {
  constexpr float kFadeIn = 1.f / 48000, kFadeOut = 1.f / (48000 * 5 / 2), kMute = 1.f / 4800, kBlend = 1.f / kBarFrames;
  for (size_t i = 0; i < frames; ++i) {
    volume_ = std::clamp(volume_ + (stop_ ? -kFadeOut : kFadeIn), 0.f, 1.f);
    sound_ = std::clamp(sound_ + (mute_ ? -kMute : kMute), 0.f, 1.f);
    blend_ = std::min(blend_ + kBlend, 1.f);
    for (size_t c = 0; c < 2; ++c) {
      const auto now = [&](const std::vector<int16_t>& loop) { return static_cast<float>(loop[at_ * 2 % loop.size() + c]); };
      // Equal power: the versions share little, so a straight fade would dip in the middle.
      const float sample = blend_ < 1 ? now(loops_[before_]) * std::sqrt(1 - blend_) + now(loops_[loop_]) * std::sqrt(blend_) : now(loops_[loop_]);
      out[i * 2 + c] = static_cast<int16_t>(std::clamp(sample * volume_ * sound_, -32767.f, 32767.f));
    }
    if (++at_ == kPhraseFrames) at_ = 0;
    if (const size_t next = next_; at_ % kBarFrames == 0 && loop_ != next && blend_ > .99f) {
      before_ = loop_;
      loop_ = next;
      blend_ = 0;
    }
  }
  return !stop_ || (volume_ > 0 && sound_ > 0);
}

}  // namespace eden
