/**
 * burnout-nx (2026-11-30, the Jukebox mod): the player's own songs, FLAC or WAV, streamed and decoded to 48 kHz
 * stereo (see custom_music.h). The rate goes to 48 kHz by the same cubic (Catmull-Rom) interpolation as the title's
 * songs (wma_music.cpp), so both sources go through one resampler.
 */

#include <rex/audio/custom_music.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <vector>

extern "C" {
#include "libavcodec/avcodec.h"
#include "libavutil/mem.h"
}  // extern "C"

namespace rex::audio {

namespace {

constexpr uint32_t kOutputRate = 48000;
constexpr size_t kChunk = 64 * 1024;
constexpr size_t kAhead = 1024 * 1024;  // read ahead: about 6 s of 16-bit 44.1 kHz WAV, more of FLAC

uint16_t Le16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
uint32_t Le32(const uint8_t* p) {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
uint32_t Be24(const uint8_t* p) { return (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2]; }

std::filesystem::path PathFromUtf8(const std::string& s) {
  return std::filesystem::u8path(s);  // (C++17 here)
}

// Lower-case ASCII key of a "KEY=value" tag.
std::string KeyLower(const std::string& s) {
  std::string out = s;
  for (char& c : out)
    if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
  return out;
}

struct Header {
  enum Kind { kNone, kFlac, kWav } kind = kNone;
  uint32_t rate = 0, channels = 0, bits = 0;
  uint64_t total_frames = 0;  // per channel (0: unknown)
  uint64_t audio_begin = 0, audio_end = 0;  // the bytes of audio (FLAC frames, or WAV data)
  uint16_t wav_format = 0;   // 1 PCM, 3 float
  uint32_t wav_block = 0;    // bytes per sample frame
  uint8_t streaminfo[34] = {};
  std::string title, artist, album, album_artist;
};

void TakeVorbisComments(const uint8_t* p, size_t size, Header* h) {
  if (size < 8) return;
  const uint32_t vendor = Le32(p);
  if (size_t(vendor) + 8 > size) return;
  size_t at = 4 + vendor;
  const uint32_t count = Le32(p + at);
  at += 4;
  for (uint32_t i = 0; i < count && at + 4 <= size; ++i) {
    const uint32_t len = Le32(p + at);
    at += 4;
    if (len > size - at) break;
    const std::string entry(reinterpret_cast<const char*>(p + at), len);
    at += len;
    const size_t eq = entry.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = KeyLower(entry.substr(0, eq)), value = entry.substr(eq + 1);
    if (key == "title" && h->title.empty()) h->title = value;
    else if (key == "artist" && h->artist.empty()) h->artist = value;
    else if (key == "album" && h->album.empty()) h->album = value;
    else if ((key == "albumartist" || key == "album artist") && h->album_artist.empty()) h->album_artist = value;
  }
}

// Reads the file's header: its format, its audio's place and its tags. The stream is left anywhere.
bool ReadHeader(std::ifstream& in, uint64_t file_size, Header* h, std::string* error) {
  uint8_t magic[12] = {};
  in.seekg(0);
  in.read(reinterpret_cast<char*>(magic), 12);
  if (in.gcount() < 12) {
    *error = "too short to be a song";
    return false;
  }
  if (std::memcmp(magic, "fLaC", 4) == 0) {
    h->kind = Header::kFlac;
    uint64_t at = 4;
    bool have_info = false;
    for (int guard = 0; guard < 128; ++guard) {
      uint8_t bh[4];
      in.seekg(std::streamoff(at));
      in.read(reinterpret_cast<char*>(bh), 4);
      if (in.gcount() < 4) {
        *error = "FLAC metadata cut short";
        return false;
      }
      const bool last = bh[0] & 0x80;
      const uint32_t type = bh[0] & 0x7F, length = Be24(bh + 1);
      at += 4;
      if (at + length > file_size) {
        *error = "FLAC metadata block past the file's end";
        return false;
      }
      if (type == 0 && length >= 34) {
        in.read(reinterpret_cast<char*>(h->streaminfo), 34);
        const uint8_t* s = h->streaminfo;
        h->rate = (uint32_t(s[10]) << 12) | (uint32_t(s[11]) << 4) | (s[12] >> 4);
        h->channels = ((s[12] >> 1) & 7) + 1;
        h->bits = (((s[12] & 1) << 4) | (s[13] >> 4)) + 1;
        h->total_frames = (uint64_t(s[13] & 0x0F) << 32) | (uint64_t(s[14]) << 24) | (uint64_t(s[15]) << 16) |
                          (uint64_t(s[16]) << 8) | s[17];
        have_info = true;
      } else if (type == 4 && length < (1u << 20)) {
        std::vector<uint8_t> block(length);
        in.read(reinterpret_cast<char*>(block.data()), length);
        if (size_t(in.gcount()) == length) TakeVorbisComments(block.data(), length, h);
      }
      at += length;
      if (last) break;
    }
    if (!have_info || !h->rate || h->bits < 4 || h->bits > 32) {
      *error = "FLAC file without a usable STREAMINFO";
      return false;
    }
    h->audio_begin = at;
    h->audio_end = file_size;
    return true;
  }
  if (std::memcmp(magic, "RIFF", 4) == 0 && std::memcmp(magic + 8, "WAVE", 4) == 0) {
    h->kind = Header::kWav;
    uint64_t at = 12;
    bool have_fmt = false;
    while (at + 8 <= file_size) {
      uint8_t ch[8];
      in.seekg(std::streamoff(at));
      in.read(reinterpret_cast<char*>(ch), 8);
      if (in.gcount() < 8) break;
      const uint32_t size = Le32(ch + 4);
      const uint64_t body = at + 8;
      if (std::memcmp(ch, "fmt ", 4) == 0 && size >= 16) {
        uint8_t f[40] = {};
        in.read(reinterpret_cast<char*>(f), std::min<uint32_t>(size, 40));
        uint16_t tag = Le16(f);
        h->channels = Le16(f + 2);
        h->rate = Le32(f + 4);
        h->wav_block = Le16(f + 12);
        h->bits = Le16(f + 14);
        if (tag == 0xFFFE && size >= 40) tag = Le16(f + 24);  // WAVE_FORMAT_EXTENSIBLE: the sub-format's tag
        h->wav_format = tag;
        have_fmt = true;
      } else if (std::memcmp(ch, "data", 4) == 0) {
        h->audio_begin = body;
        h->audio_end = std::min<uint64_t>(body + size, file_size);
      } else if (std::memcmp(ch, "LIST", 4) == 0 && size >= 4 && size < (1u << 20)) {
        std::vector<uint8_t> list(size);
        in.read(reinterpret_cast<char*>(list.data()), size);
        if (size_t(in.gcount()) == size && std::memcmp(list.data(), "INFO", 4) == 0) {
          size_t p = 4;
          while (p + 8 <= size) {
            const uint32_t len = Le32(list.data() + p + 4);
            if (len > size - p - 8) break;
            std::string value(reinterpret_cast<const char*>(list.data() + p + 8), len);
            while (!value.empty() && value.back() == '\0') value.pop_back();
            if (std::memcmp(list.data() + p, "INAM", 4) == 0) h->title = value;
            else if (std::memcmp(list.data() + p, "IART", 4) == 0) h->artist = value;
            else if (std::memcmp(list.data() + p, "IPRD", 4) == 0) h->album = value;
            p += 8 + len + (len & 1);
          }
        }
      }
      at = body + size + (size & 1);
    }
    if (!have_fmt || !h->audio_begin) {
      *error = "WAV file without fmt and data chunks";
      return false;
    }
    const bool pcm = h->wav_format == 1 && (h->bits == 16 || h->bits == 24 || h->bits == 32);
    const bool flt = h->wav_format == 3 && h->bits == 32;
    if (!(pcm || flt) || !h->channels || !h->rate || h->wav_block != h->channels * (h->bits / 8)) {
      *error = "WAV encoding not supported (PCM 16/24/32-bit or 32-bit float only)";
      return false;
    }
    h->total_frames = (h->audio_end - h->audio_begin) / h->wav_block;
    return true;
  }
  *error = "not a FLAC or WAV file";
  return false;
}

}  // namespace

bool ReadCustomTrackInfo(const std::string& path, CustomTrackInfo* info, std::string* error) {
  std::string unused;
  if (!error) error = &unused;
  std::error_code ec;
  const auto fs_path = PathFromUtf8(path);
  const uint64_t size = std::filesystem::file_size(fs_path, ec);
  if (ec) {
    *error = "cannot read the file's size";
    return false;
  }
  std::ifstream in(fs_path, std::ios::binary);
  if (!in) {
    *error = "cannot open the file";
    return false;
  }
  Header h;
  if (!ReadHeader(in, size, &h, error)) return false;
  info->format = h.kind == Header::kFlac ? "flac" : "wav";
  info->title = h.title;
  info->artist = h.artist.empty() ? h.album_artist : h.artist;  // ARTIST first, the album artist only without it
  info->album = h.album;
  info->rate = h.rate;
  info->channels = h.channels;
  info->bits = h.bits;
  info->seconds = h.rate && h.total_frames ? double(h.total_frames) / h.rate : 0.0;
  return true;
}

struct CustomMusicStream::Impl {
  std::ifstream in;
  Header h;
  uint64_t next = 0;  // the next byte of audio to read
  uint32_t errors = 0;

  // FLAC
  const AVCodec* codec = nullptr;
  AVCodecContext* context = nullptr;
  AVCodecParserContext* parser = nullptr;
  AVPacket* packet = nullptr;
  AVFrame* frame = nullptr;
  std::vector<uint8_t> chunk;
  size_t chunk_at = 0;
  bool flushed = false;

  // Decoded, at the source rate, stereo interleaved (as wma_music.cpp).
  std::vector<float> fifo;
  size_t fifo_begin = 0;
  double position = 1.0;
  bool input_done = false;
  bool finished = false;

  ~Impl() {
    if (frame) av_frame_free(&frame);
    if (packet) av_packet_free(&packet);
    if (parser) av_parser_close(parser);
    if (context) avcodec_free_context(&context);
  }

  bool OpenFlac(std::string* error) {
    codec = avcodec_find_decoder(AV_CODEC_ID_FLAC);
    if (!codec) {
      *error = "no FLAC decoder in this build";
      return false;
    }
    context = avcodec_alloc_context3(codec);
    parser = av_parser_init(AV_CODEC_ID_FLAC);
    packet = av_packet_alloc();
    frame = av_frame_alloc();
    if (!context || !parser || !packet || !frame) {
      *error = "out of memory";
      return false;
    }
    context->extradata = static_cast<uint8_t*>(av_mallocz(34 + AV_INPUT_BUFFER_PADDING_SIZE));
    if (!context->extradata) {
      *error = "out of memory";
      return false;
    }
    std::memcpy(context->extradata, h.streaminfo, 34);
    context->extradata_size = 34;
    context->sample_rate = int(h.rate);
    context->channels = int(h.channels);
    if (avcodec_open2(context, codec, nullptr) < 0) {
      *error = "the FLAC decoder did not open";
      return false;
    }
    return true;
  }

  // Appends one decoded frame to the fifo as stereo float.
  void TakeFrame() {
    while (avcodec_receive_frame(context, frame) == 0) {
      const int n = frame->nb_samples;
      const int ch = frame->channels > 0 ? frame->channels : int(h.channels);
      const size_t at = fifo.size();
      fifo.resize(at + size_t(n) * 2);
      float* out = fifo.data() + at;
      const auto fmt = AVSampleFormat(frame->format);
      const auto sample = [&](int c, int i) -> float {
        switch (fmt) {
          case AV_SAMPLE_FMT_S16: return reinterpret_cast<const int16_t*>(frame->extended_data[0])[i * ch + c] / 32768.0f;
          case AV_SAMPLE_FMT_S16P: return reinterpret_cast<const int16_t*>(frame->extended_data[c])[i] / 32768.0f;
          case AV_SAMPLE_FMT_S32:
            return float(reinterpret_cast<const int32_t*>(frame->extended_data[0])[i * ch + c] / 2147483648.0);
          case AV_SAMPLE_FMT_S32P:
            return float(reinterpret_cast<const int32_t*>(frame->extended_data[c])[i] / 2147483648.0);
          default: return 0.0f;
        }
      };
      for (int i = 0; i < n; ++i) {
        const float l = sample(0, i);
        out[size_t(i) * 2 + 0] = l;
        out[size_t(i) * 2 + 1] = ch > 1 ? sample(1, i) : l;
      }
      av_frame_unref(frame);
    }
  }

  // The file's bytes read ahead by Prefetch (the loader's thread), taken by ReadChunk (the audio worker): the worker
  // never waits for the SD card. (mutex)
  std::mutex raw_mutex;
  std::vector<uint8_t> raw;
  size_t raw_at = 0;
  bool raw_done = false;
  uint32_t underruns = 0;

  // The loader's thread: reads ahead until about a second of the file is waiting. False once the file is all read.
  bool Prefetch() {
    {
      std::lock_guard<std::mutex> lock(raw_mutex);
      if (raw_done) return false;
      if (raw.size() - raw_at >= kAhead) return true;
    }
    if (next >= h.audio_end) {
      std::lock_guard<std::mutex> lock(raw_mutex);
      raw_done = true;
      return false;
    }
    const size_t want = size_t(std::min<uint64_t>(kChunk * 4, h.audio_end - next));
    std::vector<uint8_t> bytes(want);
    in.seekg(std::streamoff(next));
    in.read(reinterpret_cast<char*>(bytes.data()), want);
    const size_t got = size_t(in.gcount());
    next += got;
    std::lock_guard<std::mutex> lock(raw_mutex);
    if (!got) {
      ++errors;  // the file shrank under us
      next = h.audio_end;
      raw_done = true;
      return false;
    }
    if (raw_at > raw.size() / 2) {
      raw.erase(raw.begin(), raw.begin() + raw_at);
      raw_at = 0;
    }
    raw.insert(raw.end(), bytes.begin(), bytes.begin() + got);
    return true;
  }

  // The next piece of the file from what Prefetch read; false at its end, or when nothing is read yet (an underrun,
  // counted: the song goes on when the bytes come).
  bool ReadChunk(bool* underrun) {
    *underrun = false;
    std::lock_guard<std::mutex> lock(raw_mutex);
    const size_t have = raw.size() - raw_at;
    if (!have) {
      if (raw_done) return false;
      *underrun = true;
      ++underruns;
      return false;
    }
    const size_t take = std::min(have, kChunk);
    chunk.assign(raw.begin() + raw_at, raw.begin() + raw_at + take);
    raw_at += take;
    chunk.resize(take + AV_INPUT_BUFFER_PADDING_SIZE);
    std::memset(chunk.data() + take, 0, AV_INPUT_BUFFER_PADDING_SIZE);
    chunk.resize(take);
    chunk_at = 0;
    return true;
  }
  std::vector<uint8_t> wav_left;  // a WAV sample frame cut by a chunk's end
  // Diagnostics (0.4.0, the first Switch tests): parser calls, those that took and gave nothing, packets sent,
  // a parser given up on.
  uint64_t parses = 0, idle_parses = 0, packets = 0;
  bool stuck = false;

  void SendPacket(const uint8_t* data, int size) {
    if (av_new_packet(packet, size) < 0) return;
    std::memcpy(packet->data, data, size_t(size));
    if (avcodec_send_packet(context, packet) < 0) ++errors;
    av_packet_unref(packet);
    TakeFrame();
  }

  // More decoded samples into the fifo; false when the input is done.
  bool DecodeMore() {
    if (h.kind == Header::kWav) {
      bool underrun = false;
      if (!ReadChunk(&underrun)) {
        if (!underrun) input_done = true;
        return false;
      }
      if (!wav_left.empty()) {
        chunk.insert(chunk.begin(), wav_left.begin(), wav_left.end());
        wav_left.clear();
      }
      const uint32_t bytes = h.bits / 8;
      const size_t frames = chunk.size() / h.wav_block;
      const size_t at = fifo.size();
      fifo.resize(at + frames * 2);
      float* out = fifo.data() + at;
      for (size_t i = 0; i < frames; ++i) {
        const uint8_t* f = chunk.data() + i * h.wav_block;
        auto s = [&](uint32_t c) -> float {
          const uint8_t* p = f + size_t(c) * bytes;
          if (h.wav_format == 3) {
            float v;
            std::memcpy(&v, p, 4);  // little endian on both targets
            return v;
          }
          if (bytes == 2) return int16_t(Le16(p)) / 32768.0f;
          if (bytes == 3) return float(int32_t((uint32_t(p[0]) << 8) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 24)) / 2147483648.0);
          return float(int32_t(Le32(p)) / 2147483648.0);
        };
        const float l = s(0);
        out[i * 2 + 0] = l;
        out[i * 2 + 1] = h.channels > 1 ? s(1) : l;
      }
      // A partial sample frame at a chunk's end: kept for the next chunk.
      const size_t whole = frames * h.wav_block;
      wav_left.assign(chunk.begin() + whole, chunk.end());
      return true;
    }
    // FLAC: the parser cuts the bytes into frames for the decoder.
    for (uint32_t spins = 0;; ++spins) {
      if (spins > 100000) {  // a parser that neither takes bytes nor gives frames: give the song up, never hang
        ++errors;
        stuck = true;
        input_done = true;
        return false;
      }
      if (chunk_at >= chunk.size()) {
        bool underrun = false;
        if (!ReadChunk(&underrun)) {
          if (underrun) return false;
          if (!flushed) {  // the parser's last frame, then the decoder's
            flushed = true;
            uint8_t* out = nullptr;
            int out_size = 0;
            av_parser_parse2(parser, context, &out, &out_size, nullptr, 0, AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
            if (out_size > 0) SendPacket(out, out_size);
            avcodec_send_packet(context, nullptr);
            TakeFrame();
            return true;
          }
          input_done = true;
          return false;
        }
      }
      uint8_t* out = nullptr;
      int out_size = 0;
      const int used = av_parser_parse2(parser, context, &out, &out_size, chunk.data() + chunk_at,
                                        int(chunk.size() - chunk_at), AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
      if (used < 0) {
        ++errors;
        chunk_at = chunk.size();
        continue;
      }
      chunk_at += size_t(used);
      ++parses;
      if (used == 0 && out_size == 0) ++idle_parses;
      if (out_size > 0) {
        ++packets;
        const size_t before = fifo.size();
        SendPacket(out, out_size);
        if (fifo.size() > before) return true;
      }
    }
  }

  size_t Read(float* out, size_t count) {
    const double step = double(h.rate) / kOutputRate;
    size_t written = 0;
    while (written < count) {
      const size_t pairs = fifo.size() / 2 - fifo_begin;
      const size_t i = size_t(position);
      if (i + 2 >= pairs) {
        if (!input_done) {
          if (DecodeMore()) continue;
          if (!input_done) {  // an underrun: silence now, the song goes on when the bytes come
            std::fill(out + written * 2, out + count * 2, 0.0f);
            return count;
          }
        }
        if (i + 1 >= pairs) {
          finished = true;
          break;
        }
      }
      const float* s = fifo.data() + (fifo_begin + i - 1) * 2;
      const float t = float(position - double(i));
      const bool last = i + 2 >= pairs;
      for (int c = 0; c < 2; ++c) {
        const float p0 = s[c], p1 = s[2 + c], p2 = s[4 + c], p3 = last ? p2 : s[6 + c];
        const float v = p1 + 0.5f * t * (p2 - p0 + t * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 +
                                                         t * (3.0f * (p1 - p2) + p3 - p0)));
        out[written * 2 + c] = std::clamp(v, -1.0f, 1.0f);
      }
      ++written;
      position += step;
      const size_t whole = size_t(position);
      if (whole > 4096) {
        const size_t drop = whole - 1;
        fifo_begin += drop;
        position -= double(drop);
        if (fifo_begin * 2 > fifo.size() / 2) {
          fifo.erase(fifo.begin(), fifo.begin() + fifo_begin * 2);
          fifo_begin = 0;
        }
      }
    }
    return written;
  }
};

CustomMusicStream::CustomMusicStream(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
CustomMusicStream::~CustomMusicStream() = default;

std::unique_ptr<CustomMusicStream> CustomMusicStream::Open(const std::string& path, std::string* error) {
  std::string unused;
  if (!error) error = &unused;
  auto impl = std::make_unique<Impl>();
  std::error_code ec;
  const auto fs_path = PathFromUtf8(path);
  const uint64_t size = std::filesystem::file_size(fs_path, ec);
  if (ec) {
    *error = "cannot read the file's size";
    return nullptr;
  }
  impl->in.open(fs_path, std::ios::binary);
  if (!impl->in) {
    *error = "cannot open the file";
    return nullptr;
  }
  if (!ReadHeader(impl->in, size, &impl->h, error)) return nullptr;
  impl->in.clear();
  impl->next = impl->h.audio_begin;
  if (impl->h.kind == Header::kFlac && !impl->OpenFlac(error)) return nullptr;
  // One pair of silence before the first sample, as the cubic reads one pair back.
  impl->fifo.assign(2, 0.0f);
  for (int i = 0; i < 8 && impl->Prefetch(); ++i) {
  }
  // Decode the start now (on the loader's thread): a file that opens but does not decode is refused here, not heard
  // as silence.
  for (int i = 0; i < 64 && impl->fifo.size() < 2 + 2 * 4096 && !impl->input_done; ++i) impl->DecodeMore();
  if (impl->fifo.size() <= 2) {
    *error = impl->errors ? "the audio did not decode" : "no audio in the file";
    return nullptr;
  }
  return std::unique_ptr<CustomMusicStream>(new CustomMusicStream(std::move(impl)));
}

size_t CustomMusicStream::Read(float* stereo_out, size_t count) {
  if (impl_->finished) return 0;
  return impl_->Read(stereo_out, count);
}
bool CustomMusicStream::Prefetch() { return impl_->Prefetch(); }
uint32_t CustomMusicStream::underruns() const {
  std::lock_guard<std::mutex> lock(impl_->raw_mutex);
  return impl_->underruns;
}
bool CustomMusicStream::finished() const { return impl_->finished; }
uint32_t CustomMusicStream::source_rate() const { return impl_->h.rate; }
uint32_t CustomMusicStream::source_channels() const { return impl_->h.channels; }
uint32_t CustomMusicStream::source_bits() const { return impl_->h.bits; }
double CustomMusicStream::seconds() const {
  return impl_->h.rate && impl_->h.total_frames ? double(impl_->h.total_frames) / impl_->h.rate : 0.0;
}
uint32_t CustomMusicStream::decode_errors() const { return impl_->errors; }
std::string CustomMusicStream::Diagnostics() const {
  char b[160];
  std::snprintf(b, sizeof(b), "%llu parses (%llu idle), %llu packets, %u errors, %u underruns%s, %zu samples waiting",
                (unsigned long long)impl_->parses, (unsigned long long)impl_->idle_parses,
                (unsigned long long)impl_->packets, impl_->errors, impl_->underruns, impl_->stuck ? ", parser stuck" : "",
                impl_->fifo.size() / 2 - impl_->fifo_begin);
  return b;
}

}  // namespace rex::audio
