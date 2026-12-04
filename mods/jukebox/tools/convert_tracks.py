#!/usr/bin/env python3
"""Prepare songs for the Burnout Revenge Jukebox mod, on a desktop computer (never on the console).

The Jukebox plays FLAC and WAV (PCM 16/24/32-bit or 32-bit float, mono or stereo) natively. This tool:

  * copies FLAC and WAV files the Jukebox already plays, byte for byte (nothing is re-encoded);
  * converts anything else FFmpeg can read (MP3, AAC/M4A, ALAC, OGG Vorbis, Opus, AIFF, WMA, ...) to FLAC,
    losslessly from what the decoder gives: the source's sample rate and channel count are kept; a lossless source
    keeps its bit depth (16 or 24 bits); a lossy source (decoded to floating point) is stored as 24-bit FLAC so no
    extra rounding is added. Nothing is normalised, compressed, resampled or dithered unless you ask (--rate);
  * keeps the tags (title, artist, album, ...) in the FLAC file;
  * checks every output: it decodes without error, has the source's length, rate and channels, and for a lossless
    source decodes to exactly the same samples (MD5 of the PCM);
  * never touches the source files and never overwrites an output (use --overwrite to replace).

Conversion cannot add quality a lossy source does not have: an MP3 converted to FLAC sounds like the MP3.

Usage:
  python convert_tracks.py SOURCE [SOURCE ...] [-o OUTPUT_FOLDER] [--rate 48000] [--overwrite] [--ffmpeg PATH]

  SOURCE    a file or a folder (folders are read recursively; their layout is kept under OUTPUT_FOLDER)
  -o        where the prepared songs go (default: ./converted). Copy its contents into
            switch/burnout-nx/mods/jukebox/custom_tracks/ on the SD card.
  --rate    resample to this rate with FFmpeg's SoX resampler (precision 28 bits, triangular dither when stored
            at 16 bits). Off by default: the Jukebox resamples to the console's 48 kHz itself, as it does the game's
            own songs, and a 44.1 kHz source should stay 44.1 kHz on disk.
  --ffmpeg  the ffmpeg executable (ffprobe is looked for beside it); default: from PATH.

Needs FFmpeg 4.0 or newer (ffmpeg and ffprobe). Windows: winget install Gyan.FFmpeg; macOS: brew install ffmpeg;
Linux: your package manager.
"""
import argparse
import json
import os
import shutil
import subprocess
import sys

NATIVE_WAV_CODECS = {"pcm_s16le", "pcm_s24le", "pcm_s32le", "pcm_f32le"}
LOSSLESS_CODECS = {"flac", "alac", "wavpack", "ape", "tta", "pcm_s16le", "pcm_s24le", "pcm_s32le", "pcm_f32le",
                   "pcm_s16be", "pcm_s24be", "pcm_s32be", "pcm_f32be", "pcm_u8", "pcm_s8", "mlp", "truehd"}
AUDIO_EXTENSIONS = {".flac", ".wav", ".mp3", ".m4a", ".aac", ".alac", ".ogg", ".oga", ".opus", ".aif", ".aiff",
                    ".wma", ".wv", ".ape", ".tta", ".mka", ".caf"}


def fail(message):
    print("error: " + message, file=sys.stderr)
    sys.exit(2)


def find_tools(ffmpeg_arg):
    ffmpeg = ffmpeg_arg or shutil.which("ffmpeg")
    if not ffmpeg or not os.path.exists(ffmpeg) and not shutil.which(ffmpeg):
        fail("ffmpeg was not found. Install FFmpeg (Windows: winget install Gyan.FFmpeg) or give --ffmpeg PATH.")
    folder = os.path.dirname(os.path.abspath(ffmpeg)) if os.path.exists(ffmpeg) else ""
    ffprobe = None
    for name in ("ffprobe.exe", "ffprobe"):
        if folder and os.path.exists(os.path.join(folder, name)):
            ffprobe = os.path.join(folder, name)
    ffprobe = ffprobe or shutil.which("ffprobe")
    if not ffprobe:
        fail("ffprobe was not found beside ffmpeg or on PATH; it comes with FFmpeg.")
    return ffmpeg, ffprobe


def run(cmd):
    return subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")


def probe(ffprobe, path):
    r = run([ffprobe, "-v", "error", "-show_streams", "-show_format", "-of", "json", path])
    if r.returncode != 0:
        return None, (r.stderr.strip() or "ffprobe could not read it")
    data = json.loads(r.stdout or "{}")
    audio = [s for s in data.get("streams", []) if s.get("codec_type") == "audio"]
    if not audio:
        return None, "no audio stream"
    s = audio[0]
    info = {
        "codec": s.get("codec_name", ""),
        "rate": int(s.get("sample_rate", 0) or 0),
        "channels": int(s.get("channels", 0) or 0),
        "sample_fmt": s.get("sample_fmt", ""),
        "bits": int(s.get("bits_per_raw_sample", 0) or s.get("bits_per_sample", 0) or 0),
        "duration": float(data.get("format", {}).get("duration", 0) or s.get("duration", 0) or 0),
        "tags": {k.lower(): v for k, v in (data.get("format", {}).get("tags", {}) or {}).items()},
    }
    return info, None


def pcm_md5(ffmpeg, path, fmt):
    """MD5 of the decoded samples (FFmpeg's md5 muxer), to prove a lossless conversion changed none of them."""
    r = run([ffmpeg, "-v", "error", "-i", path, "-map", "0:a:0", "-c:a", "pcm_" + fmt, "-f", "md5", "-"])
    return r.stdout.strip() if r.returncode == 0 else None


def plan(src, info, rate):
    """What to do: ('copy', None) or ('flac', [ffmpeg arguments]) and a line saying why."""
    native = (info["codec"] == "flac" or info["codec"] in NATIVE_WAV_CODECS) and info["channels"] in (1, 2)
    if native and not rate:
        return "copy", None, "already plays natively (%s, %d Hz, %d ch, %s bits): copied as it is" % (
            info["codec"], info["rate"], info["channels"], info["bits"] or "?")
    lossless = info["codec"] in LOSSLESS_CODECS
    # A 16-bit lossless source stays 16-bit; everything else (24-bit, 32-bit, float, every lossy decoder's output) is
    # stored at 24 bits, FLAC's usual maximum, so no rounding to 16 bits is added.
    sixteen = lossless and (info["bits"] == 16 or (not info["bits"] and info["sample_fmt"] in ("s16", "s16p")))
    bits = 16 if sixteen else 24
    sample_fmt = "s16" if bits == 16 else "s32"
    args = ["-map", "0:a:0", "-map_metadata", "0", "-c:a", "flac", "-compression_level", "8", "-sample_fmt", sample_fmt]
    if bits == 24:
        args += ["-bits_per_raw_sample", "24"]
    why = "%s -> FLAC %d-bit (%s source)" % (info["codec"], bits, "lossless" if lossless else "lossy")
    if info["channels"] > 2:
        args += ["-ac", "2"]
        why += ", %d channels mixed to stereo (the console plays two)" % info["channels"]
    if rate:
        filt = "aresample=%d:resampler=soxr:precision=28" % rate
        if bits == 16:
            filt += ":dither_method=triangular"
        args += ["-af", filt]
        why += ", resampled %d -> %d Hz (SoX, precision 28)" % (info["rate"], rate)
    return "flac", args, why


def validate(ffmpeg, ffprobe, src, src_info, out, action, rate):
    info, err = probe(ffprobe, out)
    if err:
        return "the output does not read back: " + err
    if abs(info["duration"] - src_info["duration"]) > 0.06 and src_info["duration"] > 0:
        return "length %.3f s, the source has %.3f s" % (info["duration"], src_info["duration"])
    want_rate = rate or src_info["rate"]
    if info["rate"] != want_rate:
        return "rate %d Hz, expected %d Hz" % (info["rate"], want_rate)
    if info["channels"] != min(src_info["channels"], 2):
        return "%d channels, expected %d" % (info["channels"], min(src_info["channels"], 2))
    r = run([ffmpeg, "-v", "error", "-i", out, "-f", "null", "-"])
    if r.returncode != 0 or r.stderr.strip():
        return "decoding the output reported: " + (r.stderr.strip()[:300] or "an error")
    if action == "copy":
        return None
    if src_info["codec"] in LOSSLESS_CODECS and not rate and src_info["channels"] <= 2:
        fmt = "s16le" if info["sample_fmt"] in ("s16", "s16p") else "s32le"
        a, b = pcm_md5(ffmpeg, src, fmt), pcm_md5(ffmpeg, out, fmt)
        if not a or a != b:
            return "the decoded samples differ from the source's (lossless conversion expected)"
    return None


def main():
    ap = argparse.ArgumentParser(description="Prepare songs for the Jukebox mod (FLAC/WAV, lossless).")
    ap.add_argument("sources", nargs="+")
    ap.add_argument("-o", "--output", default="converted")
    ap.add_argument("--rate", type=int, default=0)
    ap.add_argument("--overwrite", action="store_true")
    ap.add_argument("--ffmpeg")
    a = ap.parse_args()
    if a.rate and a.rate not in (32000, 44100, 48000, 88200, 96000):
        fail("--rate must be 32000, 44100, 48000, 88200 or 96000")
    ffmpeg, ffprobe = find_tools(a.ffmpeg)
    out_root = os.path.abspath(a.output)
    jobs = []
    for src in a.sources:
        src = os.path.abspath(src)
        if os.path.isdir(src):
            for folder, _, files in os.walk(src):
                for f in sorted(files):
                    if os.path.splitext(f)[1].lower() in AUDIO_EXTENSIONS:
                        p = os.path.join(folder, f)
                        jobs.append((p, os.path.relpath(p, src)))
        elif os.path.isfile(src):
            jobs.append((src, os.path.basename(src)))
        else:
            print("skipped %s: no such file or folder" % src)
    if not jobs:
        fail("nothing to convert")
    done = failed = skipped = 0
    for src, rel in jobs:
        info, err = probe(ffprobe, src)
        if err:
            print("FAILED  %s: %s" % (rel, err)); failed += 1; continue
        action, args, why = plan(src, info, a.rate)
        ext = os.path.splitext(src)[1].lower() if action == "copy" else ".flac"
        out = os.path.join(out_root, os.path.splitext(rel)[0] + ext)
        if os.path.abspath(out) == os.path.abspath(src):
            print("skipped %s: the output would be the source itself" % rel); skipped += 1; continue
        if os.path.exists(out) and not a.overwrite:
            print("skipped %s: %s exists (--overwrite replaces it)" % (rel, out)); skipped += 1; continue
        os.makedirs(os.path.dirname(out), exist_ok=True)
        tmp = out + ".part"
        if action == "copy":
            shutil.copyfile(src, tmp)
        else:
            r = run([ffmpeg, "-v", "error", "-y", "-i", src] + args + ["-f", "flac", tmp])
            if r.returncode != 0:
                if os.path.exists(tmp): os.remove(tmp)
                print("FAILED  %s: ffmpeg: %s" % (rel, r.stderr.strip()[:300])); failed += 1; continue
        problem = validate(ffmpeg, ffprobe, src, info, tmp, action, a.rate)
        if problem:
            os.remove(tmp)
            print("FAILED  %s: %s" % (rel, problem)); failed += 1; continue
        os.replace(tmp, out)
        # 0.5.2: the song's embedded picture (its attached cover), if any, beside it as Song.jpg: the Jukebox shows it.
        # An existing picture is kept unless --overwrite. No picture: the Jukebox shows its EA placeholder.
        cover = os.path.splitext(out)[0] + ".jpg"
        if a.overwrite or not os.path.exists(cover):
            r = run([ffmpeg, "-v", "error", "-y", "-i", src, "-an", "-map", "0:v:0?", "-frames:v", "1",
                     "-vf", "scale='min(512,iw)':'min(512,ih)':force_original_aspect_ratio=decrease", "-q:v", "3",
                     cover + ".part.jpg"])
            if r.returncode == 0 and os.path.exists(cover + ".part.jpg") and os.path.getsize(cover + ".part.jpg") > 0:
                os.replace(cover + ".part.jpg", cover)
                print("        cover: %s" % os.path.relpath(cover, out_root))
            elif os.path.exists(cover + ".part.jpg"):
                os.remove(cover + ".part.jpg")
        tags = info["tags"]
        print("ok      %s -> %s\n        %s; %s / %s / %s; %.2f s" % (
            rel, os.path.relpath(out, out_root), why, tags.get("artist", "?"), tags.get("title", "?"),
            tags.get("album", "?"), info["duration"]))
        done += 1
    print("\n%d prepared, %d skipped, %d failed. Output: %s" % (done, skipped, failed, out_root))
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
