/**
 * burnout-nx (2026-11-29): an XMP title playlist's song, ASF + WMA 1/2, decoded to 48 kHz stereo (see wma_music.h).
 *
 * The ASF reader is the part of the format a music file uses: the header's file and stream properties (with the
 * audio spread's descrambling), then the data object's fixed-size packets, their payloads (single or multiple, plain
 * or compressed) put back together into media objects. Each media object is cut into block_align pieces for the
 * decoder, as FFmpeg's own ASF demuxer does. The rate goes to 48 kHz by cubic (Catmull-Rom) interpolation.
 */

#include <rex/audio/wma_music.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include <rex/logging.h>

extern "C" {
#include "libavcodec/avcodec.h"
#include "libavutil/mem.h"
}  // extern "C"

namespace rex::audio {

namespace {

constexpr uint32_t kOutputRate = 48000;

struct Guid {
  uint8_t b[16];
};

// A GUID's bytes as ASF stores them: the first three fields little endian.
constexpr Guid MakeGuid(uint32_t d1, uint16_t d2, uint16_t d3, uint8_t a, uint8_t b, uint8_t c, uint8_t d,
                        uint8_t e, uint8_t f, uint8_t g, uint8_t h) {
  return Guid{{uint8_t(d1), uint8_t(d1 >> 8), uint8_t(d1 >> 16), uint8_t(d1 >> 24), uint8_t(d2), uint8_t(d2 >> 8),
               uint8_t(d3), uint8_t(d3 >> 8), a, b, c, d, e, f, g, h}};
}

constexpr Guid kHeaderObject = MakeGuid(0x75B22630, 0x668E, 0x11CF, 0xA6, 0xD9, 0x00, 0xAA, 0x00, 0x62, 0xCE, 0x6C);
constexpr Guid kDataObject = MakeGuid(0x75B22636, 0x668E, 0x11CF, 0xA6, 0xD9, 0x00, 0xAA, 0x00, 0x62, 0xCE, 0x6C);
constexpr Guid kFileProperties =
    MakeGuid(0x8CABDCA1, 0xA947, 0x11CF, 0x8E, 0xE4, 0x00, 0xC0, 0x0C, 0x20, 0x53, 0x65);
constexpr Guid kStreamProperties =
    MakeGuid(0xB7DC0791, 0xA9B7, 0x11CF, 0x8E, 0xE6, 0x00, 0xC0, 0x0C, 0x20, 0x53, 0x65);
constexpr Guid kAudioMedia = MakeGuid(0xF8699E40, 0x5B4D, 0x11CF, 0xA8, 0xFD, 0x00, 0x80, 0x5F, 0x5C, 0x44, 0x2B);
constexpr Guid kAudioSpread = MakeGuid(0xBFC3CD50, 0x618F, 0x11CF, 0x8B, 0xB2, 0x00, 0xAA, 0x00, 0xB4, 0xE2, 0x20);

bool SameGuid(const uint8_t* p, const Guid& g) { return std::memcmp(p, g.b, 16) == 0; }

uint16_t Le16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
uint32_t Le32(const uint8_t* p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }
uint64_t Le64(const uint8_t* p) { return uint64_t(Le32(p)) | (uint64_t(Le32(p + 4)) << 32); }

}  // namespace

struct WmaMusicStream::Impl {
  std::vector<uint8_t> file;

  // ASF
  uint32_t packet_size = 0;
  uint32_t duration_ms = 0;  // 0.5.1: play duration less the preroll
  size_t packets_begin = 0;
  size_t packets_end = 0;
  size_t next_packet = 0;
  uint32_t stream_number = 0;
  uint32_t spread_span = 1;
  uint32_t spread_packet = 0;
  uint32_t spread_chunk = 0;
  // The media object being put together.
  std::vector<uint8_t> object;
  uint32_t object_number = 0;
  size_t object_filled = 0;
  bool object_open = false;

  // WAVEFORMATEX
  uint16_t format_tag = 0;
  uint32_t channels = 0;
  uint32_t rate = 0;
  uint32_t avg_bytes = 0;
  uint32_t block_align = 0;
  std::vector<uint8_t> extradata;

  // FFmpeg
  const AVCodec* codec = nullptr;
  AVCodecContext* context = nullptr;
  AVPacket* packet = nullptr;
  AVFrame* frame = nullptr;
  uint32_t errors = 0;

  // Decoded, at the source rate, stereo interleaved; fifo_begin is the first pair not yet dropped.
  std::vector<float> fifo;
  size_t fifo_begin = 0;
  double position = 1.0;  // source pairs from fifo_begin (one pair of history kept before it for the cubic)
  bool input_done = false;
  bool finished = false;

  ~Impl() {
    if (frame) av_frame_free(&frame);
    if (packet) av_packet_free(&packet);
    if (context) avcodec_free_context(&context);
  }

  bool ParseHeader(std::string* error);
  bool OpenDecoder(std::string* error);
  bool DecodeMore();
  void ParsePacket(const uint8_t* p, const uint8_t* end);
  void Fragment(uint32_t number, uint32_t offset, uint32_t total, const uint8_t* data, size_t size);
  void MediaObject(const uint8_t* data, size_t size);
  void DecodeBlock(const uint8_t* data, size_t size);
  void TakeFrame();
  size_t Read(float* out, size_t count);
};

bool WmaMusicStream::Impl::ParseHeader(std::string* error) {
  const uint8_t* base = file.data();
  const size_t size = file.size();
  if (size < 30 || !SameGuid(base, kHeaderObject)) {
    *error = "not an ASF file";
    return false;
  }
  const uint64_t header_size = Le64(base + 16);
  if (header_size > size || header_size < 30) {
    *error = "ASF header larger than the file";
    return false;
  }
  bool have_stream = false;
  size_t pos = 30;
  while (pos + 24 <= header_size) {
    const uint8_t* o = base + pos;
    const uint64_t object_size = Le64(o + 16);
    if (object_size < 24 || pos + object_size > header_size) break;
    if (SameGuid(o, kFileProperties) && object_size >= 104) {
      packet_size = Le32(o + 92);  // minimum data packet size (equal to the maximum in a file of fixed packets)
      // 0.5.1: the play duration (100 ns units) includes the preroll (ms).
      const uint64_t play_ms = Le64(o + 64) / 10000, preroll_ms = Le64(o + 80);
      if (play_ms > preroll_ms && play_ms - preroll_ms < 24ull * 3600 * 1000) duration_ms = uint32_t(play_ms - preroll_ms);
    } else if (SameGuid(o, kStreamProperties) && object_size >= 78 && !have_stream) {
      const uint32_t type_length = Le32(o + 64);
      const uint32_t ec_length = Le32(o + 68);
      const uint16_t flags = Le16(o + 72);
      const uint8_t* type_data = o + 78;
      if (SameGuid(o + 24, kAudioMedia) && type_length >= 18 && 78 + uint64_t(type_length) + ec_length <= object_size) {
        format_tag = Le16(type_data + 0);
        channels = Le16(type_data + 2);
        rate = Le32(type_data + 4);
        avg_bytes = Le32(type_data + 8);
        block_align = Le16(type_data + 12);
        const uint16_t cb = Le16(type_data + 16);
        if (18 + uint32_t(cb) <= type_length) extradata.assign(type_data + 18, type_data + 18 + cb);
        stream_number = flags & 0x7F;
        if (SameGuid(o + 40, kAudioSpread) && ec_length >= 5) {
          const uint8_t* ec = type_data + type_length;
          spread_span = ec[0];
          spread_packet = Le16(ec + 1);
          spread_chunk = Le16(ec + 3);
        }
        have_stream = true;
      }
    }
    pos += size_t(object_size);
  }
  if (!have_stream) {
    *error = "no audio stream in the ASF header";
    return false;
  }
  if (format_tag != 0x160 && format_tag != 0x161) {
    *error = "audio format " + std::to_string(format_tag) + " is not WMA 1 or WMA 2";
    return false;
  }
  if (!packet_size || !block_align || !channels || channels > 2 || !rate) {
    *error = "ASF stream with no packet size, block size, channels or rate";
    return false;
  }
  if (spread_span <= 1 || !spread_chunk || !spread_packet) spread_span = 1;

  // The data object follows the header.
  pos = size_t(header_size);
  if (pos + 50 > size || !SameGuid(base + pos, kDataObject)) {
    *error = "no ASF data object after the header";
    return false;
  }
  const uint64_t data_size = Le64(base + pos + 16);
  packets_begin = pos + 50;
  packets_end = (data_size >= 50 && pos + data_size <= size) ? size_t(pos + data_size) : size;
  next_packet = packets_begin;
  return true;
}

bool WmaMusicStream::Impl::OpenDecoder(std::string* error) {
  codec = avcodec_find_decoder(format_tag == 0x160 ? AV_CODEC_ID_WMAV1 : AV_CODEC_ID_WMAV2);
  if (!codec) {
    *error = "FFmpeg has no WMA decoder in this build";
    return false;
  }
  context = avcodec_alloc_context3(codec);
  packet = av_packet_alloc();
  frame = av_frame_alloc();
  if (!context || !packet || !frame) {
    *error = "out of memory for the decoder";
    return false;
  }
  context->sample_rate = int(rate);
  context->channels = int(channels);
  context->bit_rate = int64_t(avg_bytes) * 8;
  context->block_align = int(block_align);
  if (!extradata.empty()) {
    context->extradata = static_cast<uint8_t*>(av_mallocz(extradata.size() + AV_INPUT_BUFFER_PADDING_SIZE));
    if (!context->extradata) {
      *error = "out of memory for the decoder";
      return false;
    }
    std::memcpy(context->extradata, extradata.data(), extradata.size());
    context->extradata_size = int(extradata.size());
  }
  if (avcodec_open2(context, codec, nullptr) < 0) {
    *error = "the WMA decoder did not open";
    return false;
  }
  // One pair of silence before the song: the cubic's history for its first sample.
  fifo.assign(2, 0.0f);
  return true;
}

// Reads packets until at least one more frame was decoded or the data has ended. false at the end.
bool WmaMusicStream::Impl::DecodeMore() {
  const size_t before = fifo.size();
  while (fifo.size() == before) {
    if (next_packet + packet_size > packets_end || next_packet < packets_begin) {
      if (!input_done) {
        input_done = true;
        avcodec_send_packet(context, nullptr);  // drain
        TakeFrame();
      }
      return fifo.size() != before;
    }
    const uint8_t* p = file.data() + next_packet;
    next_packet += packet_size;
    ParsePacket(p, p + packet_size);
  }
  return true;
}

void WmaMusicStream::Impl::ParsePacket(const uint8_t* p, const uint8_t* end) {
  auto read_var = [&](uint32_t type, uint32_t* out) -> bool {
    const size_t n = type == 3 ? 4 : type;
    if (size_t(end - p) < n) return false;
    *out = type == 0 ? 0 : type == 1 ? p[0] : type == 2 ? Le16(p) : Le32(p);
    p += n;
    return true;
  };
  if (p >= end) return;
  if (p[0] & 0x80) {  // error correction data
    const uint32_t ec_length = p[0] & 0x0F;
    p += 1 + ec_length;
  }
  if (end - p < 2) return;
  const uint8_t length_flags = p[0];
  const uint8_t property_flags = p[1];
  p += 2;
  const bool multiple = length_flags & 1;
  uint32_t packet_length = 0, sequence = 0, padding = 0;
  if (!read_var((length_flags >> 5) & 3, &packet_length) || !read_var((length_flags >> 1) & 3, &sequence) ||
      !read_var((length_flags >> 3) & 3, &padding))
    return;
  if (end - p < 6) return;
  p += 6;  // send time, duration
  // An explicit packet length shorter than the packet: the rest is padding too.
  if (packet_length && packet_length < packet_size) padding += packet_size - packet_length;
  const uint8_t* const packet_start = end - packet_size;
  if (padding > size_t(end - packet_start)) return;
  const uint8_t* payload_end = end - padding;
  if (payload_end < p) return;
  end = payload_end;

  const uint32_t replicated_type = property_flags & 3;
  const uint32_t offset_type = (property_flags >> 2) & 3;
  const uint32_t object_type = (property_flags >> 4) & 3;
  uint32_t count = 1, payload_length_type = 2;
  if (multiple) {
    if (p >= end) return;
    count = p[0] & 0x3F;
    payload_length_type = (p[0] >> 6) & 3;
    ++p;
  }
  for (uint32_t i = 0; i < count && p < end; ++i) {
    const uint32_t stream = p[0] & 0x7F;
    ++p;
    uint32_t number = 0, offset = 0, replicated = 0;
    if (!read_var(object_type, &number) || !read_var(offset_type, &offset) || !read_var(replicated_type, &replicated))
      return;
    if (replicated == 1) {
      // Compressed payload: offset is the presentation time; one byte of time delta, then whole media objects,
      // each after a one-byte length.
      if (p >= end) return;
      ++p;
      uint32_t length = uint32_t(end - p);
      if (multiple && !read_var(payload_length_type, &length)) return;
      if (length > size_t(end - p)) return;
      const uint8_t* sub = p;
      const uint8_t* sub_end = p + length;
      while (sub < sub_end) {
        const uint32_t sub_length = sub[0];
        ++sub;
        if (sub_length > size_t(sub_end - sub)) break;
        if (stream == stream_number) MediaObject(sub, sub_length);
        sub += sub_length;
      }
      p = sub_end;
      continue;
    }
    if (replicated > size_t(end - p)) return;
    const uint32_t total = replicated >= 8 ? Le32(p) : 0;
    p += replicated;
    uint32_t length = uint32_t(end - p);
    if (multiple && !read_var(payload_length_type, &length)) return;
    if (length > size_t(end - p)) return;
    if (stream == stream_number) Fragment(number, offset, total, p, length);
    p += length;
  }
}

void WmaMusicStream::Impl::Fragment(uint32_t number, uint32_t offset, uint32_t total, const uint8_t* data,
                                    size_t size) {
  if (!total) {  // no size given: the fragment is the whole object
    MediaObject(data, size);
    return;
  }
  if (offset == 0) {
    object.assign(total, 0);
    object_number = number;
    object_filled = 0;
    object_open = true;
  }
  if (!object_open || number != object_number || offset != object_filled || offset + size > object.size()) {
    object_open = false;  // a lost fragment: drop the object
    return;
  }
  std::memcpy(object.data() + offset, data, size);
  object_filled += size;
  if (object_filled == object.size()) {
    object_open = false;
    MediaObject(object.data(), object.size());
  }
}

void WmaMusicStream::Impl::MediaObject(const uint8_t* data, size_t size) {
  std::vector<uint8_t> descrambled;
  if (spread_span > 1 && size == size_t(spread_packet) * spread_span) {
    // The audio spread (FFmpeg's asf_deinterleave): chunks written column by column.
    descrambled.resize(size);
    for (size_t offset = 0; offset + spread_chunk <= size; offset += spread_chunk) {
      const size_t index = offset / spread_chunk;
      const size_t row = index / spread_span;
      const size_t column = index % spread_span;
      const size_t from = row + column * (spread_packet / spread_chunk);
      if ((from + 1) * spread_chunk > size) return;
      std::memcpy(descrambled.data() + offset, data + from * spread_chunk, spread_chunk);
    }
    data = descrambled.data();
  }
  for (size_t at = 0; at + block_align <= size; at += block_align) DecodeBlock(data + at, block_align);
}

void WmaMusicStream::Impl::DecodeBlock(const uint8_t* data, size_t size) {
  if (av_new_packet(packet, int(size)) < 0) return;
  std::memcpy(packet->data, data, size);
  const int sent = avcodec_send_packet(context, packet);
  av_packet_unref(packet);
  if (sent < 0) {
    ++errors;
    return;
  }
  TakeFrame();
}

void WmaMusicStream::Impl::TakeFrame() {
  while (avcodec_receive_frame(context, frame) == 0) {
    const int n = frame->nb_samples;
    const int ch = frame->channels > 0 ? frame->channels : int(channels);
    const size_t at = fifo.size();
    fifo.resize(at + size_t(n) * 2);
    float* out = fifo.data() + at;
    const auto fmt = AVSampleFormat(frame->format);
    for (int i = 0; i < n; ++i) {
      float l = 0.0f, r = 0.0f;
      if (fmt == AV_SAMPLE_FMT_FLTP) {
        l = reinterpret_cast<const float*>(frame->extended_data[0])[i];
        r = ch > 1 ? reinterpret_cast<const float*>(frame->extended_data[1])[i] : l;
      } else if (fmt == AV_SAMPLE_FMT_FLT) {
        const float* s = reinterpret_cast<const float*>(frame->extended_data[0]) + size_t(i) * ch;
        l = s[0];
        r = ch > 1 ? s[1] : l;
      } else if (fmt == AV_SAMPLE_FMT_S16P) {
        l = reinterpret_cast<const int16_t*>(frame->extended_data[0])[i] / 32768.0f;
        r = ch > 1 ? reinterpret_cast<const int16_t*>(frame->extended_data[1])[i] / 32768.0f : l;
      } else if (fmt == AV_SAMPLE_FMT_S16) {
        const int16_t* s = reinterpret_cast<const int16_t*>(frame->extended_data[0]) + size_t(i) * ch;
        l = s[0] / 32768.0f;
        r = ch > 1 ? s[1] / 32768.0f : l;
      }
      out[size_t(i) * 2 + 0] = l;
      out[size_t(i) * 2 + 1] = r;
    }
    av_frame_unref(frame);
  }
}

size_t WmaMusicStream::Impl::Read(float* out, size_t count) {
  const double step = double(rate) / kOutputRate;
  size_t written = 0;
  while (written < count) {
    // The cubic reads pairs [i - 1, i + 2] around position i (+ fraction), counted from fifo_begin.
    const size_t pairs = fifo.size() / 2 - fifo_begin;
    const size_t i = size_t(position);
    if (i + 2 >= pairs) {
      if (!input_done && DecodeMore()) continue;
      // The end: what is left is played without the samples after it.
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
    // Drop what the cubic no longer needs, now and then.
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

WmaMusicStream::WmaMusicStream(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
WmaMusicStream::~WmaMusicStream() = default;

std::unique_ptr<WmaMusicStream> WmaMusicStream::Open(std::vector<uint8_t> file, std::string* error) {
  std::string unused;
  if (!error) error = &unused;
  auto impl = std::make_unique<Impl>();
  impl->file = std::move(file);
  if (!impl->ParseHeader(error) || !impl->OpenDecoder(error)) return nullptr;
  return std::unique_ptr<WmaMusicStream>(new WmaMusicStream(std::move(impl)));
}

size_t WmaMusicStream::Read(float* stereo_out, size_t count) {
  if (impl_->finished) return 0;
  return impl_->Read(stereo_out, count);
}

bool WmaMusicStream::finished() const { return impl_->finished; }
uint32_t WmaMusicStream::source_rate() const { return impl_->rate; }
uint32_t WmaMusicStream::source_channels() const { return impl_->channels; }
uint32_t WmaMusicStream::decode_errors() const { return impl_->errors; }
uint32_t WmaMusicStream::duration_ms() const { return impl_->duration_ms; }

}  // namespace rex::audio
