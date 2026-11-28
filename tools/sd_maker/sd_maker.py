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
    add --compress to either make: the disc is extracted to a work folder on this PC and game_root is its compressed
    copy (H.265 movies when ffmpeg is on PATH, LZ4 blocks; docs/media-compression-burnout.md), about 1.1 GB smaller.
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
    pass


class Cancelled(MakerError):
    def __init__(self):
        super().__init__("Cancelled.")


class Job:
    """Progress, log and cancel for one run; the GUI gives its own callbacks, the command line prints."""

    def __init__(self, log=None, progress=None):
        self._log = log or (lambda text: print(text, flush=True))
        self._progress = progress or (lambda done, total, text: None)
        self.cancel_event = threading.Event()

    def log(self, text):
        self._log(text)

    def progress(self, done, total, text=""):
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
                raise MakerError(str(error))
        if not self.entries:
            raise MakerError("The disc image's file system is empty.")
        self.xex = next((e for p, e in self.entries if p.lower() == "default.xex" and not e["is_dir"]), None)
        if self.xex is None:
            raise MakerError("There is no default.xex at the root of this disc image: not an Xbox 360 game disc.")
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
            raise MakerError("This disc is title %08X, not Burnout Revenge (%08X)." % (self.title_id, TITLE_ID))
        if self.xex_sha256 != EXPECTED_XEX_SHA256:
            raise MakerError(
                "default.xex on this disc is not the one the port was made from (SHA-256 %s, %s bytes; expected %s, "
                "%s bytes: title 454107DC, executable 0.0.0.4). The port's addresses would be wrong for it."
                % (self.xex_sha256, f"{self.xex['size']:,}", EXPECTED_XEX_SHA256, f"{EXPECTED_XEX_SIZE:,}"))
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
        raise MakerError("%s failed. Full output: %s" % (title, self.log_path))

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
# The whole job
# ---------------------------------------------------------------------------------------------------------------

def compress_available():
    """(lz4 module present, ffmpeg on PATH): what the compression step can do on this PC."""
    try:
        import lz4.block  # noqa: F401
        lz4_ok = True
    except ImportError:
        lz4_ok = False
    return lz4_ok, shutil.which("ffmpeg") is not None and shutil.which("ffprobe") is not None


def compress_game(extracted, game_root, job):
    """tools/burnout_media/compress_game_root.py from the extracted disc into game_root. Without the lz4 module the
    extracted disc is used as it is; without ffmpeg the movies stay WMV3 (both still play)."""
    lz4_ok, ffmpeg_ok = compress_available()
    if not lz4_ok:
        job.log("Compression skipped: Python's lz4 module is missing (pip install lz4). game_root is the plain disc.")
        return False
    if not ffmpeg_ok:
        job.log("ffmpeg / ffprobe are not on PATH: the movies stay WMV3, the other files are packed.")
    cmd = [sys.executable, "-I", os.path.join(TOOLS, "burnout_media", "compress_game_root.py"), extracted, game_root,
           "--movies", "hevc" if ffmpeg_ok else "keep"]
    job.log("Compressing into %s" % game_root)
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8",
                            errors="replace")
    for line in proc.stdout:
        if job.cancel_event.is_set():
            proc.kill()
            raise Cancelled()
        line = line.rstrip()
        if line:
            job.log(line)
    if proc.wait() != 0:
        raise MakerError("The compression step failed (see the lines above and %s)." %
                         os.path.join(game_root, "media_manifest.json"))
    return True


def make_sd(image, destination, job, nro_source=None, build=False, repo=REPO, settings="player", keep_settings=True,
            deko3d_tools=None, compress=False, work=None):
    """Checks the disc, extracts it to <destination>/switch/burnout-nx/game_root, gets the NRO (built here or from a
    finished build) and writes renut.toml and sd_maker_info.txt. Returns the package folder."""
    if not build and not nro_source:
        raise MakerError("Choose where the NRO comes from: build it here, or a finished build.")
    started = datetime.datetime.now()
    job.log("Reading %s" % image)
    disc = DiscImage(image)
    disc.check_xex(job)
    job.log(disc.summary())
    package_dir = os.path.join(os.path.abspath(destination), "switch", PACKAGE)
    os.makedirs(package_dir, exist_ok=True)
    nro = None
    if not build:
        nro = find_nro(nro_source)  # fail before the long copy when the choice is wrong
    game_root = os.path.join(package_dir, "game_root")
    # With compress the disc goes to a work folder first (the build reads it there) and game_root is its compressed
    # copy; the work folder stays for later runs (a rerun redoes only what changed).
    extracted = os.path.abspath(work or os.path.join(REPO, "out", "sd_maker", "extracted")) if compress else game_root
    extract_game(disc, extracted, job)
    if compress:
        compressed = compress_game(extracted, game_root, job)
        if not compressed:
            extract_game(disc, game_root, job)
    if build:
        # The PC tools that read the game through app/assets (the generator, the PC app) leave their file index next
        # to the game folder: cache/vfs_index_game_root.bin, with this PC's view of the files. It is not the
        # console's: when this run made it, it is taken out again so the console writes its own at the first start.
        index = os.path.join(package_dir, "cache", "vfs_index_game_root.bin")
        index_was_there = os.path.exists(index)
        try:
            nro = build_nro(repo, extracted, job, deko3d_tools=deko3d_tools)
        finally:
            if not index_was_there and os.path.isfile(index):
                os.remove(index)
                try:
                    os.rmdir(os.path.dirname(index))
                except OSError:
                    pass
    placed, sha = place_nro(nro, package_dir, job)
    write_settings(package_dir, settings, keep_settings, job)
    info = [
        "Burnout Revenge for Nintendo Switch (burnout-nx), made by the SD maker %s" % started.strftime("%Y-%m-%d %H:%M"),
        "disc:     %s (%s)" % (os.path.basename(image), disc.layout),
        "xex:      SHA-256 %s (title 454107DC, executable %s)" % (disc.xex_sha256, disc.version or "?"),
        "NRO:      %s, SHA-256 %s, %s" % (NRO_NAME, sha, "built on this PC from the disc" if build else
                                          "from a finished build: %s" % os.path.basename(os.path.normpath(nro_source))),
        "settings: renut.toml (%s)" % settings,
        "game:     %s" % ("compressed (game_root/media_manifest.json)" if compress else "the disc's files as they are"),
        "",
        "Copy the 'switch' folder to the root of the SD card (merge it with the one there), then start Burnout Revenge",
        "from the homebrew menu opened in application mode (hold R while starting a game). Never share this folder:",
        "game_root and the NRO hold the game.",
    ]
    with open(os.path.join(package_dir, "sd_maker_info.txt"), "w", encoding="utf-8") as fh:
        fh.write("\n".join(info) + "\n")
    job.log("Done: %s (%s)" % (package_dir, str(datetime.datetime.now() - started).split(".")[0]))
    return package_dir


def main(argv=None):
    parser = argparse.ArgumentParser(description="Burnout Revenge disc image to the Switch SD card folder.")
    sub = parser.add_subparsers(dest="command", required=True)
    p = sub.add_parser("check", help="check a disc image")
    p.add_argument("image")
    p = sub.add_parser("prereqs", help="list what the build on this PC needs")
    p.add_argument("--repo", default=REPO)
    p = sub.add_parser("make", help="make the SD folder")
    p.add_argument("image")
    p.add_argument("destination", help="an SD card's root, or any folder (switch/burnout-nx is made inside)")
    src = p.add_mutually_exclusive_group(required=True)
    src.add_argument("--nro-from", help="a finished build: build folder, release folder or .nro")
    src.add_argument("--build", action="store_true", help="build the NRO on this PC from the disc")
    p.add_argument("--repo", default=REPO, help="the checkout to build in (default: this one)")
    p.add_argument("--deko3d-tools", help="a folder with spirv-cross-build/ and uam-build/ to copy instead of building")
    p.add_argument("--settings", choices=("player", "tester"), default="player")
    p.add_argument("--replace-settings", action="store_true", help="replace an existing renut.toml (kept as .bak)")
    p.add_argument("--compress", action="store_true", help="game_root as a compressed copy (H.265 movies, LZ4 blocks)")
    p.add_argument("--work", help="with --compress: where the disc is extracted first (default out/sd_maker/extracted)")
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
            make_sd(args.image, args.destination, job, nro_source=args.nro_from, build=args.build,
                    repo=os.path.abspath(args.repo), settings=args.settings, keep_settings=not args.replace_settings,
                    deko3d_tools=args.deko3d_tools, compress=args.compress, work=args.work)
    except MakerError as error:
        print("error: %s" % error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
