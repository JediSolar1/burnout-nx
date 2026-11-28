#!/usr/bin/env python3
"""Tests of tools/sd_maker/sd_maker.py on a small XDVDFS image made here (no game data):
    python tools/tests/test_sd_maker.py
"""
import hashlib
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "sd_maker"))
import sd_maker  # noqa: E402

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"


def fake_xex(title=sd_maker.TITLE_ID, filler=b"code"):
    """A file with a XEX2 header that has only the execution info (title id, version 0.0.0.4)."""
    head = bytearray(0x40)
    head[0:4] = b"XEX2"
    struct.pack_into(">I", head, 0x14, 1)
    struct.pack_into(">II", head, 0x18, 0x00040006, 0x20)
    struct.pack_into(">IIII", head, 0x20, 0x223759FA, 4, 0, title)
    return bytes(head) + filler * 100


def make_image(path, tree):
    """tree: {name: bytes | dict}. Writes an XDVDFS image whose partition starts at offset 0."""
    sectors = {}
    next_sector = [34]

    def alloc(data):
        sector = next_sector[0]
        sectors[sector] = data
        next_sector[0] += max(1, -(-len(data) // SECTOR))
        return sector

    def table(folder):
        rows = []
        for name, value in folder.items():
            if isinstance(value, dict):
                data, attrs = table(value), 0x10
            else:
                data, attrs = value, 0x20
            rows.append((name.encode("latin-1"), alloc(data) if data else 0, len(data), attrs))
        out = bytearray()
        for index, (name, sector, size, attrs) in enumerate(rows):
            entry = struct.pack("<HHIIBB", 0, 0, sector, size, attrs, len(name)) + name
            entry += b"\xff" * (-len(entry) % 4)
            if index + 1 < len(rows):
                struct.pack_into("<H", entry := bytearray(entry), 2, (len(out) + len(entry)) // 4)
            out += entry
        return bytes(out) + b"\xff" * (-len(out) % SECTOR)

    root = table(tree)
    root_sector = alloc(root)
    vd = bytearray(SECTOR)
    vd[0:20] = MAGIC
    struct.pack_into("<II", vd, 0x14, root_sector, len(root))
    vd[0x7EC:0x7EC + 20] = MAGIC
    sectors[32] = bytes(vd)
    with open(path, "wb") as fh:
        for sector, data in sorted(sectors.items()):
            fh.seek(sector * SECTOR)
            fh.write(data)
        fh.truncate(next_sector[0] * SECTOR)


class Quiet(sd_maker.Job):
    def __init__(self):
        self.lines = []
        super().__init__(log=self.lines.append)


class SdMakerTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = self.tmp.name
        self.xex = fake_xex()
        self.tree = {"default.xex": self.xex, "data": {"a.bin": b"A" * 5000, "sub": {"b.bin": b"B" * 10}},
                     "$SystemUpdate": {"su.bin": b"S" * 100}, "empty": {}}
        self.image = os.path.join(self.dir, "game.iso")
        make_image(self.image, self.tree)
        self.saved = sd_maker.EXPECTED_XEX_SHA256
        sd_maker.EXPECTED_XEX_SHA256 = hashlib.sha256(self.xex).hexdigest()
        self.nro = os.path.join(self.dir, "build", "renut.nro")
        os.makedirs(os.path.dirname(self.nro))
        with open(self.nro, "wb") as fh:
            fh.write(b"\0" * 16 + b"NRO0" + b"first build")

    def tearDown(self):
        sd_maker.EXPECTED_XEX_SHA256 = self.saved
        self.tmp.cleanup()

    def test_check(self):
        disc = sd_maker.DiscImage(self.image)
        disc.check_xex()
        self.assertEqual(disc.title_id, sd_maker.TITLE_ID)
        self.assertEqual(disc.version, "0.0.0.4")
        self.assertEqual(disc.file_count(), 3)          # the system update is left out

    def test_wrong_executable_is_refused(self):
        sd_maker.EXPECTED_XEX_SHA256 = "0" * 64
        with self.assertRaises(sd_maker.MakerError):
            sd_maker.DiscImage(self.image).check_xex()
        dest = os.path.join(self.dir, "sd")
        with self.assertRaises(sd_maker.MakerError):
            sd_maker.make_sd(self.image, dest, Quiet(), nro_source=self.nro)
        self.assertFalse(os.path.exists(dest))          # nothing written for a wrong disc

    def test_other_title_is_refused(self):
        other = os.path.join(self.dir, "other.iso")
        make_image(other, {"default.xex": fake_xex(title=0x4D5307E8)})
        with self.assertRaisesRegex(sd_maker.MakerError, "4D5307E8"):
            sd_maker.DiscImage(other).check_xex()

    def test_not_a_disc(self):
        bad = os.path.join(self.dir, "bad.iso")
        with open(bad, "wb") as fh:
            fh.write(b"\0" * 300000)
        with self.assertRaises(sd_maker.MakerError):
            sd_maker.DiscImage(bad)

    def test_make_and_make_again(self):
        dest = os.path.join(self.dir, "sd")
        package = sd_maker.make_sd(self.image, dest, Quiet(), nro_source=os.path.dirname(self.nro))
        self.assertEqual(package, os.path.join(dest, "switch", "burnout-nx"))
        root = os.path.join(package, "game_root")
        with open(os.path.join(root, "default.xex"), "rb") as fh:
            self.assertEqual(fh.read(), self.xex)
        with open(os.path.join(root, "data", "sub", "b.bin"), "rb") as fh:
            self.assertEqual(fh.read(), b"B" * 10)
        self.assertTrue(os.path.isdir(os.path.join(root, "empty")))
        self.assertFalse(os.path.exists(os.path.join(root, "$SystemUpdate")))
        self.assertTrue(sd_maker.is_nro(os.path.join(package, "burnout-nx.nro")))
        with open(os.path.join(package, "renut.toml"), encoding="utf-8") as fh:
            self.assertIn("log_file_writer = false", fh.read())
        self.assertTrue(os.path.isfile(os.path.join(package, "sd_maker_info.txt")))

        # Again with another NRO and the player's edited settings: the old NRO becomes a .bak, the settings stay,
        # a damaged game file is copied again and nothing is deleted.
        with open(os.path.join(package, "renut.toml"), "w", encoding="utf-8") as fh:
            fh.write("mine = true\n")
        with open(os.path.join(root, "data", "a.bin"), "wb") as fh:
            fh.write(b"short")
        with open(self.nro, "wb") as fh:
            fh.write(b"\0" * 16 + b"NRO0" + b"second build")
        job = Quiet()
        sd_maker.make_sd(self.image, dest, job, nro_source=self.nro, settings="tester")
        self.assertTrue(os.path.isfile(os.path.join(package, "burnout-nx.old.bak")))
        with open(os.path.join(package, "burnout-nx.nro"), "rb") as fh:
            self.assertTrue(fh.read().endswith(b"second build"))
        with open(os.path.join(package, "renut.toml"), encoding="utf-8") as fh:
            self.assertEqual(fh.read(), "mine = true\n")
        self.assertEqual(os.path.getsize(os.path.join(root, "data", "a.bin")), 5000)
        self.assertTrue(any("1 copied, 2 already there" in line for line in job.lines), job.lines)

        # Replacing the settings keeps the old file as a .bak and writes the tester flag.
        sd_maker.make_sd(self.image, dest, Quiet(), nro_source=self.nro, settings="tester", keep_settings=False)
        self.assertTrue(os.path.isfile(os.path.join(package, "renut.toml.bak")))
        self.assertTrue(os.path.isfile(os.path.join(package, "logs", "rex", "stacks_profile.flag")))

    def test_build_path_leaves_no_pc_index(self):
        # The build itself is replaced: it only does what the PC tools do beside game_root, and hands back an NRO.
        seen = {}

        def fake_build(repo, game_root, job, deko3d_tools=None):
            seen["game_root"] = game_root
            cache = os.path.join(os.path.dirname(game_root), "cache")
            os.makedirs(cache)
            with open(os.path.join(cache, "vfs_index_game_root.bin"), "wb") as fh:
                fh.write(b"pc index")
            return self.nro

        saved, sd_maker.build_nro = sd_maker.build_nro, fake_build
        try:
            package = sd_maker.make_sd(self.image, os.path.join(self.dir, "sd"), Quiet(), build=True)
        finally:
            sd_maker.build_nro = saved
        self.assertTrue(os.path.isfile(os.path.join(seen["game_root"], "default.xex")))   # extracted before the build
        self.assertFalse(os.path.exists(os.path.join(package, "cache")))
        self.assertTrue(sd_maker.is_nro(os.path.join(package, "burnout-nx.nro")))

    # ----- the run with its checks (the window's path) -----
    def options(self, **kw):
        kw.setdefault("nro_source", self.nro)
        kw.setdefault("work", os.path.join(self.dir, "work folder"))
        return sd_maker.Options(self.image, kw.pop("destination", os.path.join(self.dir, "sd card é (1)")), **kw)

    def test_run_reports_stages_files_and_paths_with_spaces(self):
        stages = []
        job = sd_maker.Job(log=lambda text: None, stage=lambda i, n, name: stages.append((i, n, name)))
        result = sd_maker.run(self.options(mode="tester"), job)
        self.assertEqual([name for _, _, name in stages],
                         ["Checking", "Extracting the disc", "Writing the NRO and settings", "Verifying"])
        self.assertEqual(stages[-1][:2], (4, 4))
        package = result["package"]
        self.assertIn("sd card é (1)", package)
        self.assertEqual([os.path.basename(os.path.normpath(p)) for p, _ in result["files"]],
                         ["burnout-nx.nro", "renut.toml", "game_root"])
        with open(os.path.join(package, "renut.toml"), encoding="utf-8") as fh:
            self.assertIn("banjo_show_fps = true", fh.read())
        self.assertTrue(os.path.isfile(os.path.join(package, "logs", "rex", "stacks_profile.flag")))
        self.assertFalse(os.path.exists(os.path.join(package, "sd_maker.lock")))
        with open(os.path.join(package, "sd_maker_info.txt"), encoding="utf-8") as fh:
            self.assertIn("mode:     Tester", fh.read())

    def test_modes_map_to_the_two_settings_kinds(self):
        self.assertEqual(self.options(mode="release").settings, "player")
        self.assertEqual(self.options(mode="player").settings, "player")
        self.assertEqual(self.options(mode="tester").settings, "tester")
        with self.assertRaises(sd_maker.MakerError):
            self.options(mode="debug")
        with self.assertRaises(sd_maker.MakerError):
            self.options(compression="zip")

    def errors(self, options):
        findings, _ = sd_maker.preflight(options, Quiet())
        return [f for f in findings if f.level == "error"]

    def test_preflight_passes_and_writes_nothing(self):
        options = self.options()
        self.assertEqual(self.errors(options), [])
        self.assertFalse(os.path.exists(options.destination))

    def test_preflight_names_every_missing_choice(self):
        found = self.errors(sd_maker.Options("", "", nro_source=None))
        text = " | ".join(f.text for f in found)
        self.assertIn("No disc image", text)
        self.assertIn("No output location", text)
        self.assertIn("No game program", text)
        self.assertTrue(all(f.fix for f in found))

    def test_preflight_space_and_write_access(self):
        saved = sd_maker.free_bytes
        sd_maker.free_bytes = lambda path: 1000
        try:
            found = self.errors(self.options())
        finally:
            sd_maker.free_bytes = saved
        self.assertTrue(any("Not enough free space" in f.text for f in found), [str(f) for f in found])
        blocker = os.path.join(self.dir, "a file")
        with open(blocker, "w") as fh:
            fh.write("x")
        found = self.errors(self.options(destination=os.path.join(blocker, "under a file")))
        self.assertTrue(any("Cannot write" in f.text for f in found), [str(f) for f in found])

    def test_preflight_bad_disc_and_bad_nro_carry_what_to_do(self):
        sd_maker.EXPECTED_XEX_SHA256 = "0" * 64
        found = self.errors(self.options())
        self.assertTrue(any("not the one the port was made from" in f.text and "North America" in f.fix
                            for f in found), [str(f) for f in found])
        sd_maker.EXPECTED_XEX_SHA256 = hashlib.sha256(self.xex).hexdigest()
        found = self.errors(self.options(nro_source=os.path.join(self.dir, "nowhere")))
        self.assertTrue(any("No NRO" in f.text for f in found))

    def test_preflight_build_needs_the_source(self):
        found = self.errors(self.options(nro_source=None, build=True, repo=self.dir))
        self.assertTrue(any("needs the burnout-nx source" in f.text for f in found), [str(f) for f in found])

    def test_run_stops_at_the_checks(self):
        options = self.options(nro_source=os.path.join(self.dir, "nowhere"))
        with self.assertRaises(sd_maker.MakerError) as caught:
            sd_maker.run(options, Quiet())
        self.assertTrue(caught.exception.hint)
        self.assertFalse(os.path.exists(options.destination))

    def test_no_success_before_the_output_is_verified(self):
        options = self.options()
        saved = sd_maker.write_settings
        sd_maker.write_settings = lambda *a, **k: None          # a run that leaves renut.toml out
        try:
            with self.assertRaisesRegex(sd_maker.MakerError, "did not pass its check"):
                sd_maker.run(options, Quiet())
        finally:
            sd_maker.write_settings = saved
        result = sd_maker.run(options, Quiet())                 # the same run again completes it
        self.assertEqual(len(result["files"]), 3)

    def test_second_run_on_the_same_folder_is_refused(self):
        options = self.options()
        os.makedirs(options.package_dir)
        with open(os.path.join(options.package_dir, "sd_maker.lock"), "w") as fh:
            fh.write(str(os.getppid()))                         # a live process that is not this one
        with self.assertRaisesRegex(sd_maker.MakerError, "Another SD maker run"):
            sd_maker.run(options, Quiet())
        with open(os.path.join(options.package_dir, "sd_maker.lock"), "w") as fh:
            fh.write("999999999")                               # a stale lock is taken over
        sd_maker.run(options, Quiet())

    @unittest.skipUnless(sd_maker.compression_tools()["lz4"], "needs Python's lz4 module")
    def test_packed_game_root_and_work_folder(self):
        options = self.options(compression="pack", clean_work=True)
        stages = []
        job = sd_maker.Job(log=lambda text: None, stage=lambda i, n, name: stages.append(name))
        result = sd_maker.run(options, job)
        self.assertIn("Compressing the game files", stages)
        root = os.path.join(result["package"], "game_root")
        self.assertTrue(os.path.isfile(os.path.join(root, "data", "a.bin.lz4b")))       # 5000 equal bytes pack
        self.assertFalse(os.path.exists(os.path.join(root, "data", "a.bin")))
        self.assertTrue(os.path.isfile(os.path.join(root, "data", "sub", "b.bin")))     # under 4 KB: as it is
        with open(os.path.join(root, "default.xex"), "rb") as fh:
            self.assertEqual(fh.read(), self.xex)
        self.assertFalse(os.path.exists(options.work))          # the tool's own work copy, deleted as asked
        # A plain copy is not mixed into a compressed game_root.
        found = self.errors(self.options(compression="off"))
        self.assertTrue(any("compressed copy" in f.text for f in found), [str(f) for f in found])

    def test_work_folder_of_someone_else_is_never_deleted(self):
        other = os.path.join(self.dir, "my files")
        os.makedirs(other)
        with open(os.path.join(other, "keep.txt"), "w") as fh:
            fh.write("mine")
        self.assertFalse(sd_maker.clean_work(other, Quiet()))
        self.assertTrue(os.path.isfile(os.path.join(other, "keep.txt")))
        with self.assertRaises(sd_maker.MakerError):
            sd_maker._mark_work(other)

    def test_finished_builds_and_layout(self):
        repo = os.path.join(self.dir, "repo")
        os.makedirs(os.path.join(repo, "nro"))
        with open(os.path.join(repo, "nro", "burnout-nx.nro"), "wb") as fh:
            fh.write(b"\0" * 16 + b"NRO0")
        found = sd_maker.finished_builds(repo)
        self.assertEqual(len(found), 1)
        self.assertIn("nro folder", found[0][1])
        lines = sd_maker.output_layout(os.path.join(self.dir, "card"))
        self.assertIn(os.path.join("card", "switch", "burnout-nx", "burnout-nx.nro"), lines[0])

    def test_not_an_nro(self):
        with open(self.nro, "wb") as fh:
            fh.write(b"not an nro at all, just some text")
        with self.assertRaises(sd_maker.MakerError):
            sd_maker.make_sd(self.image, os.path.join(self.dir, "sd"), Quiet(), nro_source=self.nro)

    def test_cancel(self):
        job = Quiet()
        job.cancel_event.set()
        with self.assertRaises(sd_maker.Cancelled):
            sd_maker.make_sd(self.image, os.path.join(self.dir, "sd"), job, nro_source=self.nro)


if __name__ == "__main__":
    unittest.main()
