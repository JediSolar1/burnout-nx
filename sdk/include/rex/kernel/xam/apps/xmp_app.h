#pragma once
/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2020 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 *
 * @modified    Tom Clay, 2026 - Adapted for ReXGlue runtime
 */

#include <atomic>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <rex/kernel/xam/apps/xmp_chooser.h>
#include <rex/kernel/xam/apps/xmp_title_player.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xam/app_manager.h>
#include <rex/thread/mutex.h>

namespace rex {
namespace kernel {
namespace xam {
namespace apps {

// Only source of docs for a lot of these functions:
// https://github.com/oukiar/freestyledash/blob/master/Freestyle/Scenes/Media/Music/ScnMusic.cpp

class XmpApp : public system::xam::App {
 public:
  enum class State : uint32_t {
    kIdle = 0,
    kPlaying = 1,
    kPaused = 2,
  };
  enum class PlaybackClient : uint32_t {
    kSystem = 0,
    kTitle = 1,
  };
  enum class PlaybackMode : uint32_t {
    // kInOrder = ?,
    kUnknown = 0,
  };
  enum class RepeatMode : uint32_t {
    // kNoRepeat = ?,
    kUnknown = 0,
  };
  struct Song {
    enum class Format : uint32_t {
      kWma = 0,
      kMp3 = 1,
    };

    uint32_t handle;
    std::u16string file_path;
    std::u16string name;
    std::u16string artist;
    std::u16string album;
    std::u16string album_artist;
    std::u16string genre;
    uint32_t track_number;
    uint32_t duration_ms;
    Format format;
  };
  struct Playlist {
    uint32_t handle;
    std::u16string name;
    uint32_t flags;
    std::vector<std::unique_ptr<Song>> songs;
    uint32_t storage_ptr = 0;  // burnout-nx: the title's XMP storage the handle was written to (its XMP_HANDLE)
  };

  explicit XmpApp(system::KernelState* kernel_state);
  ~XmpApp();  // (music_'s type is complete in xmp_app.cpp only)

  X_HRESULT XMPGetStatus(uint32_t status_ptr);

  X_HRESULT XMPCreateTitlePlaylist(uint32_t songs_ptr, uint32_t song_count,
                                   uint32_t playlist_name_ptr, const std::u16string& playlist_name,
                                   uint32_t flags, uint32_t out_song_handles,
                                   uint32_t out_playlist_handle);
  // storage_ptr (burnout-nx): the title's XMP_HANDLE, a second way to find the playlist (0: none).
  X_HRESULT XMPDeleteTitlePlaylist(uint32_t playlist_handle, uint32_t storage_ptr = 0);
  X_HRESULT XMPPlayTitlePlaylist(uint32_t playlist_handle, uint32_t song_handle, uint32_t storage_ptr = 0);
  X_HRESULT XMPContinue();
  X_HRESULT XMPStop(uint32_t unk);
  X_HRESULT XMPPause();
  X_HRESULT XMPNext();
  X_HRESULT XMPPrevious();

  X_HRESULT DispatchMessageSync(uint32_t message, uint32_t buffer_ptr,
                                uint32_t buffer_length) override;

 private:
  static const uint32_t kMsgStateChanged = 0x0A000001;
  static const uint32_t kMsgPlaybackBehaviorChanged = 0x0A000002;
  static const uint32_t kMsgPlaybackControllerChanged = 0x0A000003;

  void OnStateChanged();

  // burnout-nx (2026-11-29, xmp_title_playback): the title playlists played for real. The songs are decoded on the
  // audio worker thread (a host client of the audio system, MusicFill) and loaded on a thread of their own.
  // 0.3.3: the player's state lives in player_ (xmp_title_player.h); Apply carries out what it asks for.
  struct Music;
  Playlist* FindPlaylist(uint32_t playlist_handle, uint32_t storage_ptr);  // under global_critical_region_
  void Apply(XmpTitlePlayer::Effects effects);                            // under global_critical_region_
  void MusicStart(const Playlist* playlist, int song_index);
  // 0.4.0 (the Jukebox; 0.5.0: any chooser, xmp_chooser.h): after a change of what it would choose (any thread).
  void ChooserChanged();
  // 0.5.1: the player's state and controls for a page (xmp_chooser.h). Any thread.
  XmpMusicStatus MusicStatus();
  bool MusicControl(XmpControl what);
  void PublishChooserState();  // under global_critical_region_
  bool parked_ = false;        // no eligible song: idle without a notice (global_critical_region_)
  bool pending_skip_ = false;  // the paused song stopped being eligible: skipped at XMPContinue (same)
  XmpChoice chooser_choice_;   // the chooser's answer for the song being started (same)
  void MusicStop();
  void MusicSongEnded(bool failed);
  void MusicLoaderMain();
  static void MusicFill(void* user);  // rex::audio::AudioSystem::HostFrameCallback
  std::unique_ptr<Music> music_;

  XmpTitlePlayer player_;                    // (global_critical_region_)
  std::atomic<State> state_;                 // player_.state(), for the audio worker
  PlaybackClient playback_client_;
  PlaybackMode playback_mode_;
  RepeatMode repeat_mode_;
  uint32_t unknown_flags_;
  float volume_;
  Playlist* active_playlist_;

  rex::thread::global_critical_region global_critical_region_;
  std::unordered_map<uint32_t, Playlist*> playlists_;
  uint32_t next_playlist_handle_;
  uint32_t next_song_handle_;
};

}  // namespace apps
}  // namespace xam
}  // namespace kernel
}  // namespace rex
