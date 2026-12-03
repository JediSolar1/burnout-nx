# Jukebox mod (Burnout Revenge, Nintendo Switch port, 0.5.1)

Choose how the soundtrack plays, and add your own songs, from the game's own pause menu:
**Pause → Options → JUKEBOX**, or from the front end **Driver Details → Settings → JUKEBOX** (0.5.1).

## What it does

| PLAYBACK | What plays |
| --- | --- |
| **NORMAL** | The game's own EA Trax, exactly as the original: one rotation for menus and races, the game's own song switches and shuffle setting, a new song when one ends or you skip. No custom songs. |
| **SHUFFLE** | The game's songs only, in a random order: every song switched ON here plays once before the order is shuffled again, and the first song of a new round is never the one that just played. |
| **CUSTOM TRACKS** | Your songs only (this folder's `custom_tracks`), shuffled the same way. If there are none, or all are OFF, the music stays silent (the game's songs are not used instead). |
| **ALL MUSIC** | The game's songs and yours in one shuffled order. Every song switched ON has the same chance; nothing alternates between the two sources. |

The game still decides *when* a song starts (a song's end, a skip, its pauses and fades); the Jukebox decides
*which* song is played then. A song carries on from the menus into a race exactly as it does in the original game.

The track list shows every song with an **ENABLED** switch (A changes it). The switches apply in every mode.
For the game's own songs the switch here and the one in the game's EA TRAX menu (Driver Details) are the same
switch: change it in either place and the other shows it. The game keeps it in your profile's save, as it always
has; the Jukebox keeps no copy of its own. The switches of your own songs are kept in `config/jukebox.ini`. The song
playing is marked with `>`, and the NOW PLAYING card (the game's own EA TRAX plate, read from your copy of the game) shows its artist, title and album. A song without tags shows its file name, "Unknown Artist" and "Unknown Album". Beside the plate: PLAYING or PAUSED, the time played and, when the song's length is known, its length and a progress bar. In a race, the game's own
song banner shows the song that is playing, yours included.

Original game songs are never copied or changed. The original "Menus only / Races only" settings some versions of
Burnout have do not exist in this version (Xbox 360, 2005): only on/off and shuffle, which NORMAL keeps.

## Install

1. Copy the `jukebox` folder into `switch/burnout-nx/mods/` on the SD card, so you have
   `switch/burnout-nx/mods/jukebox/mod.ini` and, beside it, `jukebox.bnx` (the mod's code).
2. Put your songs in `switch/burnout-nx/mods/jukebox/custom_tracks/` (sub-folders are fine).
3. Start the game. The mod is on by default (`mods/mods.ini`: `jukebox = on`).

Remove: switch it off in **Pause → Options → MODS** (takes effect at the next start), or delete the folder. Your
settings (`config/jukebox.ini`) and songs are kept while it is off. With the mod off, missing, or not loadable (a
damaged `jukebox.bnx`, or one made for another version of the game), the game's EA Trax play as the game chooses
them, and the MODS page says why the mod is not running.

Updating from 0.4.x: replace `mod.ini` and add `jukebox.bnx`. Your `config` and `custom_tracks` stay as they are.
The game and the mod can be updated separately from now on, as long as the game is not older than the mod's
`host_min` (in `mod.ini`).

## Songs

| Format | Played as |
| --- | --- |
| FLAC (16 or 24 bit, any sample rate, mono or stereo) | natively, losslessly |
| WAV (PCM 16/24/32-bit or 32-bit float, mono or stereo) | natively, losslessly |
| anything else (MP3, AAC/M4A, ALAC, OGG, Opus, AIFF, WMA, ...) | convert it first with `tools/convert_tracks.py` |

- **Names:** the file's own tags (FLAC Vorbis comments, WAV `LIST/INFO`): TITLE, ARTIST (the album artist only
  when there is no artist) and ALBUM. A missing title becomes the file name (underscores as spaces); a missing artist
  or album shows as "Unknown Artist" / "Unknown Album". Unicode names, spaces and long names are fine (long names
  are shortened with "..." on screen).
- **Duplicates:** the same song in two formats (`Song.flac` and `Song.wav` in the same folder) appears once; the
  lossless FLAC is preferred.
- **Broken files** are skipped with a reason in the log (`logs/renut_*.log`, lines starting `[jukebox]`); the page
  says how many. A song that fails to play is skipped for the rest of the session, after a short wait (2 s, doubling
  for each failure in a row, at most 60 s), so a library of broken files cannot make the game spin.
- **Rescan:** choose RESCAN CUSTOM TRACKS on the JUKEBOX page after adding or removing songs (or restart the game).
- **Settings** use stable ids (`ea:07`, `custom:artist/song`), not positions, so they survive rescans and moving
  songs within a folder keeps a song's id only if its path stays the same.

## Converting songs (`tools/convert_tracks.py`, on a computer)

```
python convert_tracks.py "My Music" -o converted
```

Then copy the contents of `converted` into `custom_tracks`. What it does:

- FLAC and WAV files the Jukebox plays already are **copied byte for byte** (nothing is re-encoded).
- Everything else is converted to **FLAC**: same sample rate, same channels (more than two are mixed to stereo,
  the console plays two), a 16-bit lossless source stays 16-bit, every other source (24-bit, float, and every lossy
  decoder's output) is stored as 24-bit FLAC so no rounding is added. Tags are kept.
- No normalisation, compression, limiting, resampling or dithering unless you ask (`--rate 48000` resamples with
  FFmpeg's SoX resampler at 28-bit precision, with triangular dither when storing 16 bits).
- Every output is checked: it decodes without errors, has the source's length, rate and channels, and for a
  lossless source it decodes to exactly the source's samples (an MD5 of the PCM).
- Sources are never changed; an existing output is never overwritten (`--overwrite` replaces).
- Needs FFmpeg 4.0 or newer (`ffmpeg` and `ffprobe`): Windows `winget install Gyan.FFmpeg`, macOS
  `brew install ffmpeg`, Linux your package manager. Unicode paths and spaces work.

**Quality.** The game's own EA Trax are WMA 2 at about 160 kbit/s, 44.1 kHz stereo, decoded to floating point.
A lossless custom song keeps everything its source has; a lossy source (MP3, AAC ...) converted to FLAC keeps
exactly what the lossy file had and no more: conversion cannot restore what the lossy encoder removed. Both kinds
go through the same playback path as the game's songs: resampled to the console's 48 kHz by the same cubic
interpolation, then the game's music volume. Nothing is normalised, so a loud modern master plays louder than the
2005 EA Trax; turn MUSIC VOLUME down if you prefer. Peaks above full scale are clipped by the mixer, as for any
sound of the game.

## Controls

| Button | On the JUKEBOX page | On the MODS page |
| --- | --- | --- |
| Up / Down | choose a row | choose a mod |
| A | switch a song ON/OFF; change PLAYBACK; RESCAN | switch the mod Enabled/Disabled for the next start |
| Left / Right | change PLAYBACK | the same as A |
| ZL (Switch) / LT (pad on the PC) | next PLAYBACK mode from any row: NORMAL, SHUFFLE, CUSTOM TRACKS, ALL MUSIC, NORMAL (one step per press) | - |
| X | pause the song / play it again (0.5.1) | - |
| L (Switch) / LB | the song before this one (0.5.1) | - |
| R (Switch) / RB | the next song (0.5.1) | - |
| B | back to the menu you came from (the game stays paused) | back to the menu you came from |

The player buttons do what the game's music system can do. There is no seeking inside a song. PAUSE only holds the
sound: it never starts music the game itself has paused, and it ends when the next song starts. A button that cannot
act (no song playing) is shown grey.

The Jukebox's code is `jukebox.bnx` in this folder, loaded by the game at start when the mod is on. With the mod
switched off (or this folder removed) none of it is loaded and the game's EA Trax play as the game chooses them.

## Files

```
mods/jukebox/
  mod.ini              the mod's manifest (id jukebox, kind plugin)
  jukebox.bnx          the mod's code for the Switch (jukebox.dll for the PC build)
  README.md            this page
  config/jukebox.ini   your settings (written by the game; mode and song switches)
  custom_tracks/       your songs (FLAC, WAV)
  tools/convert_tracks.py
```

## Rebuilding

The Jukebox is a plugin: `plugins/jukebox/` in the port's repository, built apart from the program.

```
python plugins/build_plugin.py --target switch --out mods/jukebox/jukebox.bnx plugins/jukebox/jukebox_plugin.cpp
```

This needs devkitA64 only, not the game or the rest of the port's toolchain. `plugins/README.md` describes the
plugin interface and what the game checks before it runs a module.
