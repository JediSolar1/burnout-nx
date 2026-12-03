/**
 * burnout-nx (2026-11-30, the Jukebox mod): one of the player's own songs (mods/jukebox/custom_tracks/), streamed
 * from its file and decoded to 48 kHz stereo float, the audio system's frames, like wma_music.h does for the title's.
 *
 * Formats: FLAC (FFmpeg's FLAC decoder; 16 or 24 bits, any rate) and WAV (PCM 16, 24 or 32 bit, or 32-bit float).
 * Mono is played on both sides; more than two channels: the first two. The file is read 64 KiB at a time on the
 * caller's thread (the XMP song loader opens it, the audio worker reads it), so memory stays small whatever the
 * song's length. Nothing is normalised: the samples go out as they are, through the same cubic resampler as the
 * title's songs.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace rex::audio {

// What a file says about itself, read without decoding it (the Jukebox's library scan).
struct CustomTrackInfo {
  std::string format;  // "flac" or "wav"
  std::string title, artist, album;  // the file's own tags (FLAC Vorbis comments, WAV LIST/INFO), each may be empty
  uint32_t rate = 0, channels = 0, bits = 0;
  double seconds = 0.0;
};

// False (and *error says why) when the file is not one the Jukebox plays. path is UTF-8.
bool ReadCustomTrackInfo(const std::string& path, CustomTrackInfo* info, std::string* error);

class CustomMusicStream {
 public:
  ~CustomMusicStream();

  // nullptr (and *error says why) when the file cannot be opened or is not FLAC or WAV. path is UTF-8.
  static std::unique_ptr<CustomMusicStream> Open(const std::string& path, std::string* error);

  // The loader's thread, a few times a second: reads the file ahead (about 1 MiB), so Read never waits for the card.
  // False once the whole file has been read.
  bool Prefetch();

  // The audio worker: up to count stereo pairs (L R interleaved, 48 kHz). Fewer than count only once the song has
  // ended; silence when the read-ahead fell behind (counted in underruns()).
  size_t Read(float* stereo_out, size_t count);
  uint32_t underruns() const;

  bool finished() const;
  uint32_t source_rate() const;
  uint32_t source_channels() const;
  uint32_t source_bits() const;
  double seconds() const;  // 0.5.1: the song's length as its header gives it (0: not known)
  uint32_t decode_errors() const;
  std::string Diagnostics() const;  // one line for the log (counters read without a lock: approximate)

 private:
  struct Impl;
  explicit CustomMusicStream(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace rex::audio
