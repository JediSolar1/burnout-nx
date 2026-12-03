/**
 * burnout-nx (2026-11-29): one song of an XMP title playlist.
 *
 * The Xbox 360's music player (XMP) plays the songs a title lists in XMPCreateTitlePlaylist itself: the title only
 * names the files. Burnout Revenge's EA Trax are such songs (eatrax\NN.wma: ASF files with WMA 2 audio). This class
 * reads one of them from memory, decodes it with FFmpeg's WMA decoder and gives it out as 48 kHz stereo float, the
 * rate of the audio system's frames.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace rex::audio {

class WmaMusicStream {
 public:
  ~WmaMusicStream();

  // nullptr (and *error says why) when the bytes are not an ASF file with a WMA 1 or WMA 2 audio stream.
  static std::unique_ptr<WmaMusicStream> Open(std::vector<uint8_t> file, std::string* error);

  // Writes up to count stereo pairs (L R interleaved, 48 kHz) to stereo_out. Returns the pairs written: fewer
  // than count only once the song has ended.
  size_t Read(float* stereo_out, size_t count);

  bool finished() const;
  uint32_t source_rate() const;
  uint32_t source_channels() const;
  uint32_t decode_errors() const;
  // 0.5.1: the song's length from the ASF header (play duration less the preroll), 0 when the header gives none.
  uint32_t duration_ms() const;

 private:
  struct Impl;
  explicit WmaMusicStream(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace rex::audio
