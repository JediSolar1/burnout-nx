#!/usr/bin/env python3
"""burnout-nx SD maker (2026-11-27, the owner's request): from a player's own Burnout Revenge disc image to the folder
they copy to the Switch's SD card.

    <destination>/switch/burnout-nx/
        burnout-nx.nro      the port, built on this PC from the disc's default.xex, or a finished build of the same code
        renut.toml          the player settings (an existing one is kept)
        game_root/          the extracted disc, or with --compress its compressed copy (tools/burnout_media)
        sd_maker_info.txt   what was made, from what, when

The disc is checked before anything is written: an Xbox 360 XDVDFS image whose default.xex is the one this port was
recompiled from (title 454107DC, executable 0.0.0.4, SHA-256 below). Every address in the port belongs to that exact
file, so any other copy is refused.

The NRO is static recompilation of that default.xex. Two ways to get it:
  build   run the repository's documented pipeline (BUILDING.md sections 3 to 7) on this PC, with the extracted disc as
          the generator's input: generator, code generation, the post-codegen passes, shader containers, the PC build
          (its XenosRecomp translates the shaders), the Switch shader package and the everyday Switch build. Needs the
          development tools of BUILDING.md section 1 and a few hours the first time; later runs reuse what is done.
  reuse   a finished build of this repository (a build folder, a release folder or an .nro), for a PC that already
          built one. It is the same code: the build is made from the same verified default.xex.
Nothing is downloaded and nothing made here is committed: game_root and the NRO hold the game.

The GUI is sd_maker_gui.py (tools/burnout_sd_maker.bat starts it). The same steps from a command line:
    python tools/sd_maker/sd_maker.py check <image.iso>
    python tools/sd_maker/sd_maker.py make <image.iso> <destination> --nro-from <build folder | release | file.nro>
    python tools/sd_maker/sd_maker.py make <image.iso> <destination> --build [--repo <checkout>]
    python tools/sd_maker/sd_maker.py prereqs [--repo <checkout>]
    python tools/sd_maker/sd_maker.py preflight <image.iso> <destination> ...   only the checks, nothing written
    --mode release|tester         renut.toml for playing, or with the frame-rate counter, logs and profile files
    --compression off|pack|full   game_root as the disc's files, with LZ4 blocks, or with LZ4 blocks and H.265 movies
                                  (docs/media-compression-burnout.md); the disc is then extracted to a work folder first

A run (run(), which the window and "make" both call) is: every check before anything is written (preflight), the
extraction, the compression when asked, the NRO, the settings, and a check of what was written (verify_output).
A failure carries what to do about it (MakerError.hint). docs/sd-maker.md describes all of it.
"""

import argparse
import datetime
import hashlib
import json
import os
import shutil
import subprocess
import sys
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.dirname(HERE)
REPO = os.path.dirname(TOOLS)
sys.path.insert(0, TOOLS)
import extract_iso  # noqa: E402  (the repository's XDVDFS reader)

EXPECTED_XEX_SHA256 = "5258c75d9ae649ed4fb71d4e2fe8808545db16092cfe764ea1a2504f5aae2e2d"
EXPECTED_XEX_SIZE = 7385088
TITLE_ID = 0x454107DC
PACKAGE = "burnout-nx"
NRO_NAME = "burnout-nx.nro"
# Disc extras the game never opens: the console's system update (the installer template leaves the same out).
SKIP_TOP_DIRS = {"$systemupdate"}
FREE_SPACE_MARGIN = 256 << 20


class MakerError(Exception):
    """A failure the user can act on. hint: what to do next, in a sentence."""

    def __init__(self, message, hint=""):
        super().__init__(message)
        self.hint = hint or ""


class Cancelled(MakerError):
    def __init__(self):
        super().__init__("Cancelled.")


class Job:
    """Progress, log and cancel for one run; the GUI gives its own callbacks, the command line prints."""

    def __init__(self, log=None, progress=None, stage=None):
        self._log = log or (lambda text: print(text, flush=True))
        self._progress = progress or (lambda done, total, text: None)
        self._stage = stage or (lambda index, count, name: self._log("[%d/%d] %s" % (index, count, name)))
        self.cancel_event = threading.Event()

    def stage(self, index, count, name):
        """The run's current stage, 1-based."""
        self.check()
        self._stage(index, count, name)

    def log(self, text):
        self._log(text)

    def progress(self, done, total, text=""):
        """done of total when the work can be measured (bytes copied); total None when it cannot."""
        self._progress(done, total, text)

    def check(self):
        if self.cancel_event.is_set():
            raise Cancelled()


# ---------------------------------------------------------------------------------------------------------------
# The disc
# ---------------------------------------------------------------------------------------------------------------

def xex_title_and_version(header):
    """(title id, version text) from the first bytes of a XEX2 file, or (None, None)."""
    if header[:4] != b"XEX2" or len(header) < 0x18:
        return None, None
    count = extract_iso._u32(header, 0x14)
    for i in range(min(count, 64)):
        off = 0x18 + i * 8
        if off + 8 > len(header):
            break
        key, value = extract_iso.struct.unpack_from(">II", header, off)
        if key == 0x00040006 and value + 24 <= len(header):
            _media, version, _base, title = extract_iso.struct.unpack_from(">IIII", header, value)
            text = "%d.%d.%d.%d" % ((version >> 28) & 0xF, (version >> 16) & 0xFFF, (version >> 8) & 0xFF,
                                    version & 0xFF)
            return title, text
    return None, None


class DiscImage:
    """An opened Xbox 360 disc image: its file list and its default.xex checked."""

    def __init__(self, path):
        self.path = path
        if not os.path.isfile(path):
            raise MakerError("No such file: %s" % path)
        with open(path, "rb") as fh:
            try:
                self.base, self.layout = extract_iso.find_partition(fh)
                root_sector, root_size = extract_iso.read_volume_descriptor(fh, self.base)
                self.entries = list(extract_iso.walk(fh, self.base, root_sector, root_size))
            except extract_iso.ExtractError as error:
                raise MakerError(str(error), "Choose a plain Xbox 360 .iso of your disc. Convert a compressed image "
                                             "(CCI, GOD, ZAR) to .iso first.")
        if not self.entries:
            raise MakerError("The disc image's file system is empty.")
        self.xex = next((e for p, e in self.entries if p.lower() == "default.xex" and not e["is_dir"]), None)
        if self.xex is None:
            raise MakerError("There is no default.xex at the root of this disc image: not an Xbox 360 game disc.",
                             "Choose the .iso of your Burnout Revenge (Xbox 360) disc.")
        self.xex_sha256 = None
        self.title_id = None
        self.version = None

    def wanted(self):
        """The (path, entry) pairs to extract: everything but the disc's system update."""
        return [(p, e) for p, e in self.entries if p.split("/")[0].lower() not in SKIP_TOP_DIRS]

    def files_size(self):
        return sum(e["size"] for p, e in self.wanted() if not e["is_dir"])

    def file_count(self):
        return sum(1 for p, e in self.wanted() if not e["is_dir"])

    def read_entry(self, entry, job=None):
        """Yields the entry's bytes in blocks."""
        with open(self.path, "rb") as fh:
            fh.seek(self.base + entry["sector"] * extract_iso.SECTOR)
            remaining = entry["size"]
            while remaining > 0:
                if job:
                    job.check()
                block = fh.read(min(4 << 20, remaining))
                if not block:
                    raise MakerError("The disc image ends early (reading %s): is the file complete?" % entry["name"])
                remaining -= len(block)
                yield block

    def check_xex(self, job=None):
        """Reads default.xex from the image: its title, version and SHA-256. Raises MakerError when it is not the
        executable this port was made for."""
        sha = hashlib.sha256()
        head = b""
        for block in self.read_entry(self.xex, job):
            if len(head) < 0x10000:
                head += block[:0x10000 - len(head)]
            sha.update(block)
        self.xex_sha256 = sha.hexdigest()
        self.title_id, self.version = xex_title_and_version(head)
        if self.title_id is not None and self.title_id != TITLE_ID:
            raise MakerError("This disc is title %08X, not Burnout Revenge (%08X)." % (self.title_id, TITLE_ID),
                             "Choose the .iso of Burnout Revenge for Xbox 360 (North America, title 454107DC).")
        if self.xex_sha256 != EXPECTED_XEX_SHA256:
            raise MakerError(
                "default.xex on this disc is not the one the port was made from (SHA-256 %s, %s bytes; expected %s, "
                "%s bytes: title 454107DC, executable 0.0.0.4). The port's addresses would be wrong for it."
                % (self.xex_sha256, f"{self.xex['size']:,}", EXPECTED_XEX_SHA256, f"{EXPECTED_XEX_SIZE:,}"),
                "Use an unmodified dump of the North America disc. Other regions, patched or damaged copies cannot "
                "be used: dump the disc again if it is the right one.")
        return self.xex_sha256

    def summary(self):
        return ("%s: %s, %d files, %.2f GB to copy; default.xex title %s, version %s, SHA-256 %s"
                % (os.path.basename(self.path), self.layout, self.file_count(), self.files_size() / 1e9,
                   "%08X" % self.title_id if self.title_id is not None else "?", self.version or "?",
                   "matches" if self.xex_sha256 == EXPECTED_XEX_SHA256 else (self.xex_sha256 or "not read")))


def sha256_file(path, job=None):
    sha = hashlib.sha256()
    with open(path, "rb") as fh:
        while True:
            if job:
                job.check()
            block = fh.read(4 << 20)
            if not block:
                return sha.hexdigest()
            sha.update(block)


def free_bytes(path):
    probe = path
    while probe and not os.path.exists(probe):
        parent = os.path.dirname(probe)
        if parent == probe:
            break
        probe = parent
    return shutil.disk_usage(probe or ".").free


def extract_game(disc, game_root, job):
    """Extracts the disc into game_root. A file already there with the right size is kept (a run that stopped half way
    goes on where it was); default.xex is checked by hash after the copy."""
    wanted = disc.wanted()
    files = [(p, e) for p, e in wanted if not e["is_dir"]]
    todo = 0
    for path, entry in files:
        dest = extract_iso._safe_destination(game_root, path)
        if not (os.path.isfile(dest) and os.path.getsize(dest) == entry["size"]):
            todo += entry["size"]
    if todo:
        need = todo + FREE_SPACE_MARGIN
        free = free_bytes(game_root)
        if free < need:
            raise MakerError("Not enough space for the game files: %.2f GB needed, %.2f GB free at %s."
                             % (need / 1e9, free / 1e9, game_root))
    os.makedirs(game_root, exist_ok=True)
    for path, entry in wanted:
        if entry["is_dir"]:
            os.makedirs(extract_iso._safe_destination(game_root, path), exist_ok=True)
    total = sum(e["size"] for _, e in files)
    done = 0
    kept = 0
    for index, (path, entry) in enumerate(files):
        job.check()
        dest = extract_iso._safe_destination(game_root, path)
        if os.path.isfile(dest) and os.path.getsize(dest) == entry["size"]:
            kept += 1
            done += entry["size"]
            job.progress(done, total, "game files: %d of %d" % (index + 1, len(files)))
            continue
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        part = dest + ".part"
        with open(part, "wb") as out:
            for block in disc.read_entry(entry, job):
                out.write(block)
                done += len(block)
                job.progress(done, total, "game files: %d of %d, %s" % (index + 1, len(files), path))
        os.replace(part, dest)
    job.log("Game files: %d copied, %d already there (%.2f GB) in %s" % (len(files) - kept, kept, total / 1e9,
                                                                        game_root))
    xex = os.path.join(game_root, "default.xex")
    if sha256_file(xex, job) != EXPECTED_XEX_SHA256:
        raise MakerError("default.xex in %s does not match after the copy: the destination may be failing." % game_root)
    return xex


# ---------------------------------------------------------------------------------------------------------------
# Settings (keep in step with tools/make_release.ps1, which writes the same two kinds)
# ---------------------------------------------------------------------------------------------------------------

PLAYER_TOML = """# Burnout Revenge player settings (made by the SD maker). Delete a line to get its default back.
frame_cap = "Off"
language = "System"
banjo_renut_render_height_handheld = 720
banjo_renut_render_height_docked = 720
banjo_show_fps = false
log_file_writer = false
"""

TESTER_TOML = """# Burnout Revenge tester settings (made by the SD maker). Delete a line to get its default back.
frame_cap = "Off"
language = "System"
banjo_renut_render_height_handheld = 720
banjo_renut_render_height_docked = 720
# Tester settings: the frame-rate counter, and the log and profile files.
banjo_show_fps = true
log_file_writer = true
"""


def write_settings(package_dir, kind, keep_existing, job):
    toml = os.path.join(package_dir, "renut.toml")
    if keep_existing and os.path.isfile(toml):
        job.log("renut.toml: kept the one already there")
        return toml
    if os.path.isfile(toml):
        backup = _free_name(toml + ".bak")
        os.replace(toml, backup)
        job.log("renut.toml: the old one is now %s" % os.path.basename(backup))
    with open(toml, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(TESTER_TOML if kind == "tester" else PLAYER_TOML)
    if kind == "tester":
        flag = os.path.join(package_dir, "logs", "rex", "stacks_profile.flag")
        os.makedirs(os.path.dirname(flag), exist_ok=True)
        with open(flag, "w", encoding="utf-8") as fh:
            fh.write("1")
    job.log("renut.toml: %s settings written" % kind)
    return toml


def _free_name(path):
    if not os.path.exists(path):
        return path
    stem, ext = os.path.splitext(path)
    n = 2
    while os.path.exists("%s%d%s" % (stem, n, ext)):
        n += 1
    return "%s%d%s" % (stem, n, ext)


# ---------------------------------------------------------------------------------------------------------------
# The NRO
# ---------------------------------------------------------------------------------------------------------------

def is_nro(path):
    try:
        with open(path, "rb") as fh:
            head = fh.read(0x20)
        return len(head) >= 0x14 and head[0x10:0x14] == b"NRO0"
    except OSError:
        return False


def find_nro(source):
    """The NRO a finished build left: an .nro file, a build folder (renut.nro), a release or staging folder
    (switch/burnout-nx/burnout-nx.nro) or a package folder (burnout-nx.nro)."""
    if os.path.isfile(source):
        candidates = [source]
    else:
        candidates = [os.path.join(source, *p) for p in
                      (("renut.nro",), (NRO_NAME,), ("switch", PACKAGE, NRO_NAME),
                       ("COPY_TO_SD_switch_burnout-nx", NRO_NAME))]
    for path in candidates:
        if os.path.isfile(path):
            if not is_nro(path):
                raise MakerError("%s is not a Switch NRO." % path)
            return path
    raise MakerError("No NRO in %s (looked for renut.nro, burnout-nx.nro and switch/burnout-nx/burnout-nx.nro)."
                     % source)


def place_nro(nro, package_dir, job):
    """Copies the NRO in as burnout-nx.nro. One already there is renamed to a .bak beside it (nothing is deleted)."""
    dest = os.path.join(package_dir, NRO_NAME)
    sha = sha256_file(nro, job)
    if os.path.isfile(dest):
        if sha256_file(dest, job) == sha:
            job.log("NRO: the same one is already there (SHA-256 %s)" % sha[:12])
            return dest, sha
        backup = _free_name(os.path.join(package_dir, "burnout-nx.old.bak"))
        os.replace(dest, backup)
        job.log("NRO: the one there before is now %s" % os.path.basename(backup))
    size = os.path.getsize(nro)
    if free_bytes(package_dir) < size + (16 << 20):
        raise MakerError("Not enough space for the NRO at %s." % package_dir)
    part = dest + ".part"
    shutil.copyfile(nro, part)
    os.replace(part, dest)
    job.log("NRO: %s (%.1f MB, SHA-256 %s)" % (dest, size / 1e6, sha[:12]))
    return dest, sha


# ---------------------------------------------------------------------------------------------------------------
# The build on this PC (BUILDING.md sections 3 to 7, the commands as written there)
# ---------------------------------------------------------------------------------------------------------------

def _read_stamp(repo):
    try:
        with open(os.path.join(repo, "out", "sd_maker", "stamp.json"), encoding="utf-8") as fh:
            return json.load(fh)
    except (OSError, ValueError):
        return {}


def _write_stamp(repo, key, value):
    stamp = _read_stamp(repo)
    stamp[key] = value
    folder = os.path.join(repo, "out", "sd_maker")
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(folder, "stamp.json"), "w", encoding="utf-8") as fh:
        json.dump(stamp, fh, indent=1)


def _env_paths():
    """The tool locations tools/pc_env.bat uses (its defaults; tools/local_env.bat may change them)."""
    local = os.environ.get("LOCALAPPDATA", "")
    dkp = os.environ.get("DEVKITPRO", "")
    # devkitPro's installer sets an MSYS path (/opt/devkitpro), which pc_env.bat replaces the same way.
    if not dkp or dkp.startswith("/") or not os.path.isdir(os.path.join(dkp, "devkitA64")):
        dkp = "C:/devkitPro"
    dkp = os.path.normpath(dkp)
    return {
        "Visual Studio 2022 Build Tools": os.environ.get("VSROOT", r"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools") + r"\VC\Auxiliary\Build\vcvars64.bat",
        "LLVM clang": os.environ.get("LLVM_BIN", r"C:\Program Files\LLVM\bin") + r"\clang.exe",
        "Python 3.13": os.environ.get("PYTHON_DIR", os.path.join(local, r"Programs\Python\Python313")) + r"\python.exe",
        "devkitPro (devkitA64)": dkp + r"\devkitA64\bin\aarch64-none-elf-gcc.exe",
        "devkitPro switch-tools (elf2nro)": dkp + r"\tools\bin\elf2nro.exe",
    }


def _renderdoc(repo):
    work = os.path.dirname(repo)
    for candidate in (os.environ.get("RENDERDOC_DIR", ""), os.path.join(work, "tools", "RenderDoc_1.46_64"),
                      os.path.join(work, "RenderDoc_1.46_64")):
        if candidate and os.path.isfile(os.path.join(candidate, "plugins", "d3d12", "dxcompiler.dll")):
            return candidate
    return None


def _git_bash():
    for candidate in (r"C:\Program Files\Git\bin\bash.exe", r"C:\Program Files (x86)\Git\bin\bash.exe"):
        if os.path.isfile(candidate):
            return candidate
    return shutil.which("bash")


def prerequisites(repo):
    """[(name, ok, detail)] for the build on this PC. tools/local_env.bat overrides are not read here; when it exists
    the build uses its paths and these checks are only a hint."""
    rows = []
    if os.path.isfile(os.path.join(repo, "tools", "local_env.bat")):
        rows.append(("tools/local_env.bat", True, "present: the build uses its paths; the checks below are defaults"))
    for name, path in _env_paths().items():
        rows.append((name, os.path.isfile(path), path))
    rd = _renderdoc(repo)
    rows.append(("RenderDoc 1.46 (SPIR-V DXC, glslangValidator)", rd is not None, rd or "not found beside the repository"))
    bash = _git_bash()
    tools_ok = all(os.path.isfile(os.path.join(repo, "out", "deko3d_tools", *p))
                   for p in (("spirv-cross-build", "spirv-cross.exe"), ("uam-build", "uam.exe")))
    rows.append(("deko3d PC tools (spirv-cross, uam)", tools_ok or bash is not None,
                 "built" if tools_ok else ("will be built by tools/deko3d_build_tools.sh (it needs a SPIRV-Cross "
                                           "source: see that script)" if bash else "Git Bash not found")))
    rows.append(("repository", os.path.isfile(os.path.join(repo, "app", "renut_manifest.toml")), repo))
    return rows


def _link_assets(repo, game_root, job):
    """app/assets: the generator's input. Kept when it already holds the right default.xex; made as a junction to the
    extracted disc when absent; anything else is left alone and refused."""
    assets = os.path.join(repo, "app", "assets")
    xex = os.path.join(assets, "default.xex")
    if os.path.lexists(assets):
        if os.path.isfile(xex) and sha256_file(xex, job) == EXPECTED_XEX_SHA256:
            job.log("app/assets already holds the right default.xex: kept")
            return
        raise MakerError("%s exists but does not hold the right default.xex: move it away, or point it at the "
                         "extracted disc, and run again." % assets)
    result = subprocess.run(["cmd", "/c", "mklink", "/J", assets, os.path.abspath(game_root)],
                            capture_output=True, text=True)
    if result.returncode != 0:
        raise MakerError("Could not link app/assets to %s: %s" % (game_root, result.stdout + result.stderr))
    job.log("app/assets -> %s" % game_root)


class Runner:
    """Runs one command, its output to the log and to out/sd_maker/build_<time>.log."""

    def __init__(self, repo, job):
        self.repo = repo
        self.job = job
        folder = os.path.join(repo, "out", "sd_maker")
        os.makedirs(folder, exist_ok=True)
        self.log_path = os.path.join(folder, "build_%s.log" % datetime.datetime.now().strftime("%Y%m%d_%H%M%S"))
        self.proc = None

    def run(self, title, command, tries=1, ok_text=None):
        """command: a cmd.exe line run from the repository root. Retries for the random compiler crashes BUILDING.md
        names. ok_text: a line the output must contain."""
        for attempt in range(1, tries + 1):
            self.job.check()
            self.job.log("== %s%s" % (title, "" if attempt == 1 else " (try %d of %d)" % (attempt, tries)))
            seen = False
            with open(self.log_path, "a", encoding="utf-8", errors="replace") as log:
                log.write("\n== %s: %s\n" % (title, command))
                self.proc = subprocess.Popen(["cmd", "/d", "/s", "/c", command], cwd=self.repo, stdout=subprocess.PIPE,
                                             stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                                             creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
                for raw in self.proc.stdout:
                    line = raw.decode("utf-8", errors="replace").rstrip()
                    log.write(line + "\n")
                    if ok_text and ok_text in line:
                        seen = True
                    self.job.log("   " + line[:300])
                    if self.job.cancel_event.is_set():
                        self.stop()
                code = self.proc.wait()
                self.proc = None
            self.job.check()
            if code == 0 and (ok_text is None or seen):
                return
            self.job.log("   %s ended with code %d%s" % (title, code, "" if seen or not ok_text else
                                                         " without '%s'" % ok_text))
        raise MakerError("%s failed. Full output: %s" % (title, self.log_path),
                         "Run again: finished steps are kept, and compilers on some PCs crash at random, so a second "
                         "run often goes through. If it stops at the same step, send that log file to the developer.")

    def stop(self):
        proc = self.proc
        if proc and proc.poll() is None:
            subprocess.run(["taskkill", "/T", "/F", "/PID", str(proc.pid)], capture_output=True)


def build_nro(repo, game_root, job, deko3d_tools=None):
    """The build on this PC, from the extracted disc. Returns the NRO's path. Steps already done are skipped:
    the code generation and its passes when out/sd_maker/stamp.json records them for this default.xex; the builds are
    incremental (ninja)."""
    repo = os.path.abspath(repo)
    missing = [name for name, ok, _ in prerequisites(repo) if not ok]
    if missing:
        raise MakerError("The build needs: %s (BUILDING.md section 1)." % ", ".join(missing))
    _link_assets(repo, game_root, job)
    run = Runner(repo, job)
    job.log("Build log: %s" % run.log_path)
    env = r"call tools\pc_env.bat && "
    steps = 9
    done = 0

    def step(text):
        nonlocal done
        done += 1
        job.progress(done, steps, "build step %d of %d: %s" % (done, steps, text))

    # 1. The generator.
    step("code generator")
    if not os.path.isfile(os.path.join(repo, "sdk", "out", "win-amd64", "rexglue.exe")):
        if not os.path.isfile(os.path.join(repo, "out", "host", "CMakeCache.txt")):
            run.run("configure the code generator", r"tools\cfg_host.bat")
        run.run("build the code generator", r"tools\build_host.bat -- -k 0", tries=3)
    stamp = _read_stamp(repo)
    generated = os.path.join(repo, "app", "generated", "renut_register.cpp")
    # 2. Code generation from default.xex.
    step("code generation")
    if stamp.get("codegen") != EXPECTED_XEX_SHA256 or not os.path.isfile(generated):
        run.run("code generation", r"powershell -NoProfile -ExecutionPolicy Bypass -File tools\codegen.ps1")
        _write_stamp(repo, "codegen", EXPECTED_XEX_SHA256)
        _write_stamp(repo, "post_codegen", None)
    # 3. The post-codegen passes, in full (about 16 minutes).
    step("post-codegen passes")
    if _read_stamp(repo).get("post_codegen") != EXPECTED_XEX_SHA256:
        run.run("post-codegen passes (about 16 minutes)", env + "python tools\\post_codegen.py",
                ok_text="post_codegen: optimised codegen steps done")
        run.run("direct call check", env + "python tools\\direct_calls.py --check")
        _write_stamp(repo, "post_codegen", EXPECTED_XEX_SHA256)
    # 4. The shader containers and the SPIR-V DXC.
    step("shader containers")
    # The shader tools hash with XXH3: Python's xxhash package, or the repository's own xxHash as a DLL (found in a
    # from-scratch run on 2026-11-27: a PC without the package stopped here).
    if not os.path.isfile(os.path.join(repo, "out", "python", "xxhash.dll")):
        probe = subprocess.run(["cmd", "/d", "/s", "/c", env + 'python -c "import xxhash"'], cwd=repo,
                               capture_output=True, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        if probe.returncode != 0:
            run.run("XXH3 for the shader tools", r"tools\build_python_xxhash.bat")
    run.run("shader containers in the executable",
            env + r"python tools\renut_shader_dump.py --image out\renut_image.bin --out out\renut_shader_dump")
    run.run("shader containers in the game files", env + r"python tools\burnout_shader_inventory.py --game app\assets")
    run.run("DXC with SPIR-V", r"powershell -NoProfile -ExecutionPolicy Bypass -File tools\setup_local_dxc.ps1")
    # 5. The PC build: its XenosRecomp translates the shaders, and its shader cache goes into the Switch build.
    step("PC build (shader translator)")
    run.run("PC build", r"tools\build_pc.bat -- -k 0", tries=3)
    # 6. The deko3d PC tools.
    step("deko3d PC tools")
    tools_dir = os.path.join(repo, "out", "deko3d_tools")
    wanted = (("spirv-cross-build", "spirv-cross.exe"), ("uam-build", "uam.exe"))
    if not all(os.path.isfile(os.path.join(tools_dir, *p)) for p in wanted):
        if deko3d_tools:
            for sub, exe in wanted:
                os.makedirs(os.path.join(tools_dir, sub), exist_ok=True)
                shutil.copyfile(os.path.join(deko3d_tools, sub, exe), os.path.join(tools_dir, sub, exe))
            job.log("deko3d PC tools copied from %s" % deko3d_tools)
        else:
            run.run("deko3d PC tools", '"%s" tools/deko3d_build_tools.sh' % _git_bash())
    # 7. The Switch shader package.
    step("Switch shader package")
    run.run("Switch shader package", r"powershell -NoProfile -ExecutionPolicy Bypass -File tools\switch_shaders.ps1")
    # 8. The everyday Switch build.
    step("Switch build")
    run.run("Switch build", r"tools\build_switch.bat -- -k 0", tries=3)
    nro = os.path.join(repo, "app", "out", "switch", "renut.nro")
    step("done")
    if not is_nro(nro):
        raise MakerError("The Switch build ended without %s." % nro)
    job.log("Built %s" % nro)
    return nro


# ---------------------------------------------------------------------------------------------------------------
# Compression (tools/burnout_media, docs/media-compression-burnout.md)
# ---------------------------------------------------------------------------------------------------------------

# What the window offers. Each maps to compress_game_root.py's own arguments; nothing else is passed.
#   off     the disc's files as they are
#   pack    LZ4 blocks only (--movies keep): the movies stay WMV3
#   full    LZ4 blocks and the movies as H.265 (--movies hevc --encoder nvenc|x265)
COMPRESSION_MODES = ("off", "pack", "full")
# Estimated size of game_root against the disc's files (docs/media-compression-burnout.md: about 1.1 GB of 3.8 GB
# saved with H.265 movies; the packed kinds alone are about a third of that). Only for the free-space check.
COMPRESSION_SIZE = {"off": 1.0, "pack": 0.92, "full": 0.76}
_encoders = None


def compression_tools():
    """What the compression step can use on this PC: {'lz4', 'ffmpeg', 'nvenc', 'x265'} as booleans."""
    global _encoders
    try:
        import lz4.block  # noqa: F401
        lz4_ok = True
    except ImportError:
        lz4_ok = False
    ffmpeg = shutil.which("ffmpeg") is not None and shutil.which("ffprobe") is not None
    if ffmpeg and _encoders is None:
        try:
            listing = subprocess.run(["ffmpeg", "-hide_banner", "-encoders"], capture_output=True, text=True,
                                     timeout=20, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)).stdout
        except (OSError, subprocess.SubprocessError):
            listing = ""
        _encoders = ("hevc_nvenc" in listing, "libx265" in listing)
    nvenc, x265 = _encoders if ffmpeg and _encoders else (False, False)
    return {"lz4": lz4_ok, "ffmpeg": ffmpeg, "nvenc": nvenc, "x265": x265}


def compress_available():
    """(lz4 module present, ffmpeg on PATH). Kept for callers of the first version."""
    tools = compression_tools()
    return tools["lz4"], tools["ffmpeg"]


def compress_game(extracted, game_root, job, movies="hevc", encoder="nvenc"):
    """tools/burnout_media/compress_game_root.py from the extracted disc into game_root."""
    cmd = [sys.executable, "-I", os.path.join(TOOLS, "burnout_media", "compress_game_root.py"), extracted, game_root,
           "--movies", movies]
    if movies == "hevc":
        cmd += ["--encoder", encoder]
    job.log("Compressing into %s (movies: %s)" % (game_root, "H.265, %s" % encoder if movies == "hevc" else "kept"))
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8",
                            errors="replace", creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    with proc.stdout:
        for line in proc.stdout:
            if job.cancel_event.is_set():
                subprocess.run(["taskkill", "/T", "/F", "/PID", str(proc.pid)], capture_output=True)
                proc.wait()
                raise Cancelled()
            line = line.rstrip()
            if line:
                job.log("   " + line[:300])
    if proc.wait() != 0:
        raise MakerError("The compression step failed (its last lines are above).",
                         "Run again: files already done are kept. If it fails at the same place, choose a lighter "
                         "compression setting (movies kept, or off).")


# ---------------------------------------------------------------------------------------------------------------
# Where things are on this PC
# ---------------------------------------------------------------------------------------------------------------

def is_checkout(repo):
    """True when repo is the whole burnout-nx source (the build needs it), not only the installer's files."""
    return os.path.isfile(os.path.join(repo, "app", "renut_manifest.toml"))


def removable_drives():
    """[(root, label)] of removable drives (SD cards in a reader), Windows only."""
    found = []
    if os.name != "nt":
        return found
    import ctypes
    kernel = ctypes.windll.kernel32
    mask = kernel.GetLogicalDrives()
    for i in range(26):
        if not mask & (1 << i):
            continue
        root = "%s:\\" % chr(65 + i)
        if kernel.GetDriveTypeW(root) != 2:     # DRIVE_REMOVABLE
            continue
        label = ctypes.create_unicode_buffer(261)
        ok = kernel.GetVolumeInformationW(root, label, 261, None, None, None, None, 0)
        if ok:                                  # no card in the reader: no volume
            found.append((root, label.value or "removable"))
    return found


def finished_builds(repo):
    """[(path, description)] of NROs this PC already has, best first: a folder 'nro' beside the tool (where a player
    puts one they were given or built), then the checkout's release build, everyday build, staged build and releases."""
    found = []

    def add(path, text):
        if os.path.isfile(path) and is_nro(path) and all(os.path.normcase(path) != os.path.normcase(p) for p, _ in found):
            stamp = datetime.datetime.fromtimestamp(os.path.getmtime(path)).strftime("%Y-%m-%d %H:%M")
            found.append((path, "%s, %s" % (text, stamp)))

    add(os.path.join(repo, "nro", NRO_NAME), "the NRO in the tool's nro folder")
    add(os.path.join(repo, "app", "out", "switch-pgo-use", "renut.nro"), "this PC's release build (profile-guided)")
    add(os.path.join(repo, "app", "out", "switch", "renut.nro"), "this PC's everyday build")
    add(os.path.join(repo, "out", "switch_latest", "switch", PACKAGE, NRO_NAME), "the staged latest build")
    releases = os.path.join(repo, "out", "releases")
    if os.path.isdir(releases):
        names = sorted(os.listdir(releases), key=lambda n: os.path.getmtime(os.path.join(releases, n)), reverse=True)
        for name in names:
            add(os.path.join(releases, name, "switch", PACKAGE, NRO_NAME), "release %s" % name)
    return found


def default_work_folder(repo=REPO):
    """Where the disc is extracted first when game_root is not a plain copy: inside a checkout's ignored out/, else
    in the user's local application data."""
    if is_checkout(repo):
        return os.path.join(repo, "out", "sd_maker", "extracted")
    base = os.environ.get("LOCALAPPDATA") or os.path.expanduser("~")
    return os.path.join(base, "burnout-nx-sd-maker", "extracted")


WORK_MARKER = ".sd_maker_work"


def _mark_work(folder):
    os.makedirs(folder, exist_ok=True)
    marker = os.path.join(folder, WORK_MARKER)
    if not os.path.isfile(marker):
        if any(name != WORK_MARKER for name in os.listdir(folder)) and \
                not os.path.isfile(os.path.join(folder, "default.xex")):
            raise MakerError("The work folder %s holds other files." % folder,
                             "Choose an empty folder (or one an earlier run of this tool made) as the work folder.")
        with open(marker, "w", encoding="utf-8") as fh:
            fh.write("Made by the burnout-nx SD maker: an extracted disc, safe to delete.\n")


def clean_work(folder, job):
    """Deletes a work folder, only when this tool marked it as its own."""
    if not os.path.isfile(os.path.join(folder, WORK_MARKER)):
        job.log("Work folder %s was not made by this tool: left alone" % folder)
        return False
    shutil.rmtree(folder, ignore_errors=True)
    job.log("Work folder %s deleted" % folder)
    return True


def _writable(folder):
    """None when a file can be made under folder (its nearest existing parent), else the reason."""
    probe = os.path.abspath(folder)
    while not os.path.isdir(probe):
        if os.path.exists(probe):
            return "%s is a file, not a folder" % probe
        parent = os.path.dirname(probe)
        if parent == probe:
            return "the drive does not exist"
        probe = parent
    name = os.path.join(probe, ".sd_maker_write_test_%d" % os.getpid())
    try:
        with open(name, "w") as fh:
            fh.write("x")
        os.remove(name)
    except OSError as error:
        return error.strerror or str(error)
    return None


# ---------------------------------------------------------------------------------------------------------------
# The options of one run, the checks before it and the checks after it
# ---------------------------------------------------------------------------------------------------------------

class Options:
    """One run. mode: 'release' (player settings) or 'tester' (frame-rate counter, logs, profile files): the same
    game code either way, as tools/make_release.ps1's two kinds; only renut.toml and the profile flag differ."""

    def __init__(self, image, destination, mode="release", nro_source=None, build=False, repo=REPO,
                 compression="off", encoder="nvenc", keep_settings=True, work=None, clean_work=False,
                 deko3d_tools=None):
        if mode in ("player", "release"):
            mode = "release"
        elif mode != "tester":
            raise MakerError("Unknown build mode %r." % mode)
        if compression not in COMPRESSION_MODES:
            raise MakerError("Unknown compression setting %r." % compression)
        self.image = image
        self.destination = destination
        self.mode = mode
        self.nro_source = nro_source
        self.build = build
        self.repo = os.path.abspath(repo)
        self.compression = compression
        self.encoder = encoder
        self.keep_settings = keep_settings
        self.work = os.path.abspath(work) if work else default_work_folder(self.repo)
        self.clean_work = clean_work
        self.deko3d_tools = deko3d_tools

    @property
    def package_dir(self):
        return os.path.join(os.path.abspath(self.destination), "switch", PACKAGE)

    @property
    def settings(self):
        return "tester" if self.mode == "tester" else "player"

    @property
    def uses_work(self):
        return self.compression != "off"


def output_layout(destination):
    """The lines the window shows under the destination."""
    package = os.path.join(os.path.abspath(destination), "switch", PACKAGE)
    return [
        os.path.join(package, NRO_NAME) + "   the game program (NRO)",
        os.path.join(package, "renut.toml") + "   settings",
        os.path.join(package, "game_root") + os.sep + "   your disc's files",
    ]


class Finding:
    """One result of the checks before a run. level: 'error' stops the run, 'warning' does not."""

    def __init__(self, level, text, fix=""):
        self.level, self.text, self.fix = level, text, fix

    def __str__(self):
        return "%s: %s%s" % (self.level, self.text, " " + self.fix if self.fix else "")


def preflight(options, job=None, disc=None):
    """Everything that can be checked before the first byte is written: the disc image, the destination (exists,
    can be written, has the space), where the NRO comes from, the tools the chosen options need. Returns
    (findings, disc); the run goes ahead when no finding is an error."""
    out = []

    def error(text, fix=""):
        out.append(Finding("error", text, fix))

    def warning(text, fix=""):
        out.append(Finding("warning", text, fix))

    # The disc image.
    if not options.image:
        error("No disc image chosen.", "Choose your Burnout Revenge (Xbox 360) .iso in step 1.")
    elif disc is None or disc.xex_sha256 != EXPECTED_XEX_SHA256 or \
            os.path.normcase(os.path.abspath(disc.path)) != os.path.normcase(os.path.abspath(options.image)):
        disc = None
        try:
            disc = DiscImage(options.image)
            disc.check_xex(job)
        except Cancelled:
            raise
        except MakerError as failure:
            error(str(failure), failure.hint)
            disc = None
        except OSError as failure:
            error("The disc image cannot be read: %s" % (failure.strerror or failure),
                  "Check that the file is not open in another program and that you may read it.")
            disc = None

    # The destination.
    size = disc.files_size() if disc else int(3.85e9)
    if not options.destination:
        error("No output location chosen.", "Choose the SD card or a folder in step 2.")
    else:
        dest = os.path.abspath(options.destination)
        if options.image and os.path.normcase(os.path.abspath(options.image)).startswith(
                os.path.normcase(options.package_dir) + os.sep):
            error("The disc image is inside the folder that will be written.", "Choose another output location.")
        reason = _writable(dest)
        if reason:
            error("Cannot write to %s: %s." % (dest, reason),
                  "Check that the SD card is not write-protected (the switch on its side) and that the folder is "
                  "yours to write, or choose another location.")
        else:
            need = int(size * COMPRESSION_SIZE[options.compression]) + (80 << 20) + FREE_SPACE_MARGIN
            game_root = os.path.join(options.package_dir, "game_root")
            have = 0
            if options.compression == "off" and disc and os.path.isdir(game_root):
                for path, entry in disc.wanted():      # a run that goes on needs only what is missing
                    if not entry["is_dir"]:
                        there = os.path.join(game_root, *path.split("/"))
                        if os.path.isfile(there) and os.path.getsize(there) == entry["size"]:
                            have += entry["size"]
            elif options.compression != "off" and os.path.isfile(os.path.join(game_root, "media_manifest.json")):
                have = sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(game_root) for f in fs)
            free = free_bytes(dest)
            if free < need - have:
                error("Not enough free space at %s: about %.1f GB needed, %.1f GB free."
                      % (dest, (need - have) / 1e9, free / 1e9),
                      "Free some space, use a larger card, or turn compression on in step 4.")
            if os.path.isfile(os.path.join(options.package_dir, "sd_maker.lock")):
                warning("Another run may be writing to this folder (sd_maker.lock is there).",
                        "If no other SD maker window is working, this is left from a run that was stopped.")
        plain = os.path.isdir(os.path.join(options.package_dir, "game_root")) and \
            not os.path.isfile(os.path.join(options.package_dir, "game_root", "media_manifest.json"))
        packed = os.path.isfile(os.path.join(options.package_dir, "game_root", "media_manifest.json"))
        if options.compression != "off" and plain and os.listdir(os.path.join(options.package_dir, "game_root")):
            error("game_root at this location holds an uncompressed copy; a compressed one cannot be mixed into it.",
                  "Choose an empty location, move that game_root away, or set compression to Off.")
        if options.compression == "off" and packed:
            error("game_root at this location holds a compressed copy; a plain one cannot be mixed into it.",
                  "Choose an empty location, move that game_root away, or keep compression on.")

    # The work folder.
    if options.uses_work:
        reason = _writable(options.work)
        if reason:
            error("Cannot write to the work folder %s: %s." % (options.work, reason),
                  "Choose another work folder under Advanced.")
        else:
            xex = os.path.join(options.work, "default.xex")
            free = free_bytes(options.work)
            if not os.path.isfile(xex) and free < size + FREE_SPACE_MARGIN:
                error("Not enough free space for the work copy of the disc at %s: %.1f GB needed, %.1f GB free."
                      % (options.work, (size + FREE_SPACE_MARGIN) / 1e9, free / 1e9),
                      "Choose a work folder on a drive with more space under Advanced, or set compression to Off.")
            if options.destination and os.path.normcase(options.work).startswith(
                    os.path.normcase(options.package_dir) + os.sep):
                error("The work folder is inside the output folder.", "Choose another work folder under Advanced.")

    # Compression tools.
    if options.compression != "off":
        tools = compression_tools()
        if not tools["lz4"]:
            error("Compression needs Python's lz4 module, which is not installed.",
                  "Install it (py -m pip install lz4) and start the tool again, or set compression to Off.")
        if options.compression == "full":
            if not tools["ffmpeg"]:
                error("Movie compression needs ffmpeg and ffprobe, which were not found on PATH.",
                      "Install ffmpeg, or choose 'Smaller' (movies kept) or Off.")
            elif options.encoder == "nvenc" and not tools["nvenc"]:
                error("This ffmpeg has no NVIDIA H.265 encoder (hevc_nvenc).",
                      "Choose the x265 encoder under Advanced, or 'Smaller' (movies kept).")
            elif options.encoder == "x265" and not tools["x265"]:
                error("This ffmpeg has no x265 encoder (libx265).",
                      "Choose the NVIDIA encoder under Advanced, or 'Smaller' (movies kept).")

    # The NRO.
    if options.build:
        if not is_checkout(options.repo):
            error("Building the game program needs the burnout-nx source, and %s is not it." % options.repo,
                  "Choose the folder of your burnout-nx checkout under Advanced, or use a finished NRO.")
        else:
            if " " in options.repo:
                error("The source folder's path has a space in it (%s); the build scripts do not accept that."
                      % options.repo, "Move the checkout to a path without spaces (BUILDING.md).")
            missing = [name for name, ok, _ in prerequisites(options.repo) if not ok]
            if missing:
                error("The build needs tools that were not found: %s." % ", ".join(missing),
                      "Install them (BUILDING.md section 1), or use a finished NRO under Advanced.")
            free = free_bytes(options.repo)
            if free < (20 << 30):
                warning("Only %.0f GB free on the source folder's drive; a first build writes about 10 GB."
                        % (free / 1e9))
            if options.compression == "full":
                warning("H.265 movies play only when devkitPro's switch-ffmpeg package was installed before the "
                        "NRO is built (docs/media-compression-burnout.md).")
    elif not options.nro_source:
        error("No game program (NRO) to put on the card.",
              "Choose 'Build it on this PC' or a finished NRO under Advanced.")
    else:
        try:
            find_nro(options.nro_source)
        except MakerError as failure:
            error(str(failure), "Choose a build folder, a release folder or an .nro file under Advanced.")
        if options.compression == "full":
            warning("H.265 movies need an NRO built with the movie decoder (source of 2026-11-28 or later, with devkitPro's "
                    "switch-ffmpeg). An older NRO shows no movies with this setting.")
    return out, disc


def verify_output(options, disc, job):
    """Checks what a run must have made, and returns [(path, bytes)] of it. Raises MakerError when something is
    missing or wrong: a run is not reported as done before this passes."""
    package = options.package_dir
    nro = os.path.join(package, NRO_NAME)
    toml = os.path.join(package, "renut.toml")
    game_root = os.path.join(package, "game_root")
    problems = []
    if not is_nro(nro):
        problems.append("%s is missing or is not an NRO" % nro)
    if not os.path.isfile(toml) or os.path.getsize(toml) == 0:
        problems.append("%s is missing or empty" % toml)
    xex = os.path.join(game_root, "default.xex")
    if not os.path.isfile(xex) or sha256_file(xex, job) != EXPECTED_XEX_SHA256:
        problems.append("game_root/default.xex is missing or does not match the disc")
    missing = wrong = count = total = 0
    for path, entry in disc.wanted():
        if entry["is_dir"]:
            continue
        there = os.path.join(game_root, *path.split("/"))
        packed = there + ".lz4b"
        if os.path.isfile(there):
            # A plain copy has the disc's size; a re-encoded movie keeps its name with another size.
            if options.compression == "off" and os.path.getsize(there) != entry["size"]:
                wrong += 1
            total += os.path.getsize(there)
        elif options.compression != "off" and os.path.isfile(packed):
            total += os.path.getsize(packed)
        else:
            missing += 1
            continue
        count += 1
    if missing or wrong:
        problems.append("game_root: %d of the disc's %d files missing, %d with the wrong size"
                        % (missing, disc.file_count(), wrong))
    if any(name.endswith(".part") for _, _, names in os.walk(package) for name in names):
        problems.append("unfinished .part files are left in %s" % package)
    if options.mode == "tester" and not options.keep_settings and \
            not os.path.isfile(os.path.join(package, "logs", "rex", "stacks_profile.flag")):
        problems.append("the tester profile flag is missing")
    if problems:
        raise MakerError("The result did not pass its check: %s." % "; ".join(problems),
                         "Run again with the same choices: finished files are kept and only what is missing is redone. "
                         "If it fails again, the card or drive may be failing.")
    files = [(nro, os.path.getsize(nro)), (toml, os.path.getsize(toml)), (game_root + os.sep, total)]
    job.log("Checked: the NRO, renut.toml and %d game files (%.2f GB) are in place" % (count, total / 1e9))
    return files


class _Lock:
    """<package>/sd_maker.lock while a run writes there, so two windows do not write the same folder."""

    def __init__(self, package):
        self.path = os.path.join(package, "sd_maker.lock")

    def __enter__(self):
        if os.path.isfile(self.path):
            try:
                with open(self.path, encoding="utf-8") as fh:
                    pid = int(fh.read().strip() or 0)
            except (OSError, ValueError):
                pid = 0
            if pid and pid != os.getpid() and _pid_alive(pid):
                raise MakerError("Another SD maker run is writing to this folder.",
                                 "Wait for it to finish, or close it, then start again.")
        with open(self.path, "w", encoding="utf-8") as fh:
            fh.write(str(os.getpid()))
        return self

    def __exit__(self, *exc):
        try:
            os.remove(self.path)
        except OSError:
            pass


def _pid_alive(pid):
    if os.name != "nt":
        try:
            os.kill(pid, 0)
            return True
        except OSError:
            return False
    import ctypes
    handle = ctypes.windll.kernel32.OpenProcess(0x1000, False, pid)     # PROCESS_QUERY_LIMITED_INFORMATION
    if not handle:
        return False
    code = ctypes.c_ulong()
    ctypes.windll.kernel32.GetExitCodeProcess(handle, ctypes.byref(code))
    ctypes.windll.kernel32.CloseHandle(handle)
    return code.value == 259                                            # STILL_ACTIVE


def run(options, job, disc=None):
    """The whole job: check everything, extract, compress when asked, get the NRO, write the settings, verify.
    Returns {'package': folder, 'files': [(path, bytes)], 'warnings': [text]}."""
    started = datetime.datetime.now()
    stages = ["Checking", "Extracting the disc"]
    if options.compression != "off":
        stages.append("Compressing the game files")
    if options.build:
        stages.append("Building the game program")
    stages += ["Writing the NRO and settings", "Verifying"]

    def stage(name):
        job.stage(stages.index(name) + 1, len(stages), name)

    stage("Checking")
    job.log("Checking %s" % options.image)
    findings, disc = preflight(options, job, disc)
    warnings = [str(f) for f in findings if f.level == "warning"]
    for finding in findings:
        job.log(str(finding))
    errors = [f for f in findings if f.level == "error"]
    if errors:
        raise MakerError(errors[0].text, errors[0].fix)
    job.log(disc.summary())
    package_dir = options.package_dir
    os.makedirs(package_dir, exist_ok=True)
    with _Lock(package_dir):
        nro = None if options.build else find_nro(options.nro_source)
        game_root = os.path.join(package_dir, "game_root")
        stage("Extracting the disc")
        if options.uses_work:
            _mark_work(options.work)
            extracted = options.work
        else:
            extracted = game_root
        extract_game(disc, extracted, job)
        if options.compression != "off":
            stage("Compressing the game files")
            job.progress(None, None, "compressing: the movies take the longest")
            compress_game(extracted, game_root, job, movies="hevc" if options.compression == "full" else "keep",
                          encoder=options.encoder)
        if options.build:
            stage("Building the game program")
            # The PC tools that read the game through app/assets (the generator, the PC app) leave their file index
            # next to the game folder: cache/vfs_index_game_root.bin, with this PC's view of the files. It is not the
            # console's: when this run made it, it is taken out again so the console writes its own at first start.
            index = os.path.join(os.path.dirname(extracted), "cache", "vfs_index_game_root.bin")
            index_was_there = os.path.exists(index)
            try:
                nro = build_nro(options.repo, extracted, job, deko3d_tools=options.deko3d_tools)
            finally:
                if not index_was_there and os.path.isfile(index):
                    os.remove(index)
                    try:
                        os.rmdir(os.path.dirname(index))
                    except OSError:
                        pass
        stage("Writing the NRO and settings")
        job.progress(None, None, "writing the NRO and settings")
        placed, sha = place_nro(nro, package_dir, job)
        write_settings(package_dir, options.settings, options.keep_settings, job)
        info = [
            "Burnout Revenge for Nintendo Switch (burnout-nx), made by the SD maker %s" % started.strftime("%Y-%m-%d %H:%M"),
            "disc:     %s (%s)" % (os.path.basename(options.image), disc.layout),
            "xex:      SHA-256 %s (title 454107DC, executable %s)" % (disc.xex_sha256, disc.version or "?"),
            "NRO:      %s, SHA-256 %s, %s" % (NRO_NAME, sha, "built on this PC from the disc" if options.build else
                                              "from a finished build: %s" % os.path.basename(os.path.normpath(options.nro_source))),
            "mode:     %s (renut.toml: %s settings)" % ("Tester" if options.mode == "tester" else "General Release",
                                                        options.settings),
            "game:     %s" % {"off": "the disc's files as they are",
                              "pack": "packed (LZ4 blocks; game_root/media_manifest.json)",
                              "full": "compressed (H.265 movies and LZ4 blocks; game_root/media_manifest.json)"
                              }[options.compression],
            "",
            "Copy the 'switch' folder to the root of the SD card (merge it with the one there), then start Burnout Revenge",
            "from the homebrew menu opened in application mode (hold R while starting a game). Never share this folder:",
            "game_root and the NRO hold the game.",
        ]
        with open(os.path.join(package_dir, "sd_maker_info.txt"), "w", encoding="utf-8") as fh:
            fh.write("\n".join(info) + "\n")
        stage("Verifying")
        job.progress(None, None, "checking what was written")
        files = verify_output(options, disc, job)
    if options.uses_work and options.clean_work:
        clean_work(options.work, job)
    job.log("Done: %s (%s)" % (package_dir, str(datetime.datetime.now() - started).split(".")[0]))
    return {"package": package_dir, "files": files, "warnings": warnings}


def make_sd(image, destination, job, nro_source=None, build=False, repo=REPO, settings="player", keep_settings=True,
            deko3d_tools=None, compress=False, work=None):
    """The first version's entry point, kept for its callers: returns the package folder."""
    if not build and not nro_source:
        raise MakerError("Choose where the NRO comes from: build it here, or a finished build.")
    compression = "off"
    encoder = "nvenc"
    if compress:
        tools = compression_tools()
        if not tools["lz4"]:
            job.log("Compression skipped: Python's lz4 module is missing (pip install lz4). game_root is the plain disc.")
        else:
            compression = "full" if tools["nvenc"] or tools["x265"] else "pack"
            encoder = "nvenc" if tools["nvenc"] else "x265"
            if compression == "pack":
                job.log("No ffmpeg with an H.265 encoder on PATH: the movies stay WMV3, the other files are packed.")
    options = Options(image, destination, mode=settings, nro_source=nro_source, build=build, repo=repo,
                      compression=compression, encoder=encoder, keep_settings=keep_settings, work=work,
                      deko3d_tools=deko3d_tools)
    return run(options, job)["package"]


def main(argv=None):
    parser = argparse.ArgumentParser(description="Burnout Revenge disc image to the Switch SD card folder.")
    sub = parser.add_subparsers(dest="command", required=True)
    p = sub.add_parser("check", help="check a disc image")
    p.add_argument("image")
    p = sub.add_parser("prereqs", help="list what the build on this PC needs")
    p.add_argument("--repo", default=REPO)
    for name, text in (("make", "make the SD folder"), ("preflight", "only the checks before a run")):
        p = sub.add_parser(name, help=text)
        p.add_argument("image")
        p.add_argument("destination", help="an SD card's root, or any folder (switch/burnout-nx is made inside)")
        src = p.add_mutually_exclusive_group(required=True)
        src.add_argument("--nro-from", help="a finished build: build folder, release folder or .nro")
        src.add_argument("--build", action="store_true", help="build the NRO on this PC from the disc")
        p.add_argument("--repo", default=REPO, help="the checkout to build in (default: this one)")
        p.add_argument("--deko3d-tools", help="a folder with spirv-cross-build/ and uam-build/ to copy, not build")
        p.add_argument("--mode", choices=("release", "tester"), default=None,
                       help="release: player settings (default); tester: frame-rate counter, logs, profile files")
        p.add_argument("--settings", choices=("player", "tester"), default="player", help="the older name of --mode")
        p.add_argument("--replace-settings", action="store_true", help="replace an existing renut.toml (kept as .bak)")
        p.add_argument("--compression", choices=COMPRESSION_MODES, default=None,
                       help="off: the disc's files; pack: LZ4 blocks; full: LZ4 blocks and H.265 movies")
        p.add_argument("--compress", action="store_true", help="the older switch: full when ffmpeg can, else pack")
        p.add_argument("--encoder", choices=("nvenc", "x265"), default="nvenc", help="with --compression full")
        p.add_argument("--work", help="where the disc is extracted first when compressing")
        p.add_argument("--clean-work", action="store_true", help="delete that work copy when the run is done")
    args = parser.parse_args(argv)
    job = Job()
    try:
        if args.command == "check":
            disc = DiscImage(args.image)
            try:
                disc.check_xex(job)
            finally:
                print(disc.summary())
        elif args.command == "prereqs":
            for name, ok, detail in prerequisites(os.path.abspath(args.repo)):
                print("%-4s %-48s %s" % ("ok" if ok else "MISS", name, detail))
        else:
            compression = args.compression
            encoder = args.encoder
            if compression is None:
                compression = "off"
                if args.compress:
                    tools = compression_tools()
                    compression = "full" if tools["lz4"] and (tools["nvenc"] or tools["x265"]) else "pack"
                    encoder = "nvenc" if tools["nvenc"] else "x265"
            options = Options(args.image, args.destination, mode=args.mode or args.settings, nro_source=args.nro_from,
                              build=args.build, repo=args.repo, compression=compression, encoder=encoder,
                              keep_settings=not args.replace_settings, work=args.work, clean_work=args.clean_work,
                              deko3d_tools=args.deko3d_tools)
            if args.command == "preflight":
                findings, _ = preflight(options, job)
                for finding in findings:
                    print(finding)
                print("ready" if not any(f.level == "error" for f in findings) else "not ready")
                return 0 if not any(f.level == "error" for f in findings) else 1
            result = run(options, job)
            for path, size in result["files"]:
                print("  %-70s %s bytes" % (path, f"{size:,}"))
    except MakerError as error:
        print("error: %s" % error, file=sys.stderr)
        if getattr(error, "hint", ""):
            print("what to do: %s" % error.hint, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
